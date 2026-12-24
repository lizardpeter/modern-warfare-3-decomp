// Draws (engine.h): Direct3D 9's device state brought together for GfxDevice, and the shaders and vertex layouts made for
// it.
//
// Direct3D is told of each change as it happens and sorts it out at the next draw. So here: the setters note what changed,
// and a draw gives GfxDevice only that. What the engine's own caches hold (GfxCmdBufState) is read from there at the draw.

#include <string.h>

#include "engine.h"
#include "vk_pipelines.h"
#include "vk_latch.h"
#include "gfx_d3d/d3d9_vertex_element.h"
#include "qcommon/dvar.h"
#include "universal/q_shared.h"
#include "vk_platform.h"

enum
{
	PIXEL_SAMPLERS = 16,
	VERTEX_SAMPLERS = 4,
	SAMPLERS = PIXEL_SAMPLERS + VERTEX_SAMPLERS,
	ALL_SAMPLERS = (1 << SAMPLERS) - 1,
	FLOAT_CONSTANTS = GFXVK_SM3_FLOAT_CONSTANTS,
	CONSTANT_WORDS = FLOAT_CONSTANTS / 32,
	MAX_INSTANCES = 64,            // models in one draw
};

const dvar_t *r_vkModelInstancing;
VkDrawStats vkDrawStats;

// ---- what is in force ------------------------------------------------------------------------------------------
struct StageConstants
{
	float values[FLOAT_CONSTANTS][4];
	u32 copied[CONSTANT_WORDS];    // bit n: the copy in the frame's upload ring that is bound has c<n>'s value
	VkBuffer buffer;               // that copy
	VkDeviceSize offset;
};

struct SamplerSlot
{
	VkTexture *texture;
	u32 decoded;
};

// What GfxVkD3d9_States is asked with, before the engine's words are read: when none of it changed, the states haven't.
struct StateSource
{
	u32 activeStateBits[2];
	u32 blends;                    // the reference word's blend fields: whether blending is on
	bool pixelShader;
	float depthBias, slopeScaledDepthBias;
	const VkTexture *color, *depth;
};

static StageConstants s_constants[2];  // GFXVK_VS, GFXVK_PS

// The vertex registers that hold matrices the late latch turns (vk_latch.h): in each copy of them its shader has to run.
struct CameraRows
{
	u32 first, count, kind;
};
static CameraRows s_cameraRows[68];  // they don't overlap, and the engine's code constants go to c0-c63
static u32 s_cameraRowCount;
static u64 s_cameraFrame;        // the frame they belong to
static SamplerSlot s_samplers[SAMPLERS];
static float s_mipBias;
static float s_depthBias, s_slopeScaledDepthBias;

// What GfxDevice was given since the frame started (it forgets everything with each: GfxDevice::Begin).
static bool s_given;
static u64 s_givenFrame;
static u32 s_changedSamplers;    // bit n: s_samplers[n] isn't on the device; it stays so until a shader reads it
static StateSource s_givenState;
static bool s_stateGiven;

static void Fail(const char *what, const char *name)
{
	Com_Error(ERR_FATAL, "\x15" "Vulkan: %s%s%s", what, name ? ": " : "", name ? name : "");
}

static void SetRegisters(StageConstants *constants, u32 firstRegister, const float *values, u32 count)
{
	for (u32 i = 0; i < count && firstRegister + i < FLOAT_CONSTANTS; i++)
	{
		// a pass sets its literals each time it is drawn, nearly always to what they were
		const u32 c = firstRegister + i;
		if (!memcmp(constants->values[c], values + i * 4, 16))
			continue;
		memcpy(constants->values[c], values + i * 4, 16);
		constants->copied[c / 32] &= ~(1u << c % 32);
	}
}

static void DropCameraRows(u32 first, u32 count);

void VkConstants_Set(GfxVkStage stage, u32 firstRegister, const float *values, u32 count)
{
	if (stage == GFXVK_VS && s_cameraRowCount)
		DropCameraRows(firstRegister, count);
	SetRegisters(&s_constants[stage], firstRegister, values, count);
}

// These registers no longer hold a matrix to turn; the copy that is bound may have it turned.
static void DropCameraRows(u32 first, u32 count)
{
	for (u32 i = 0; i < s_cameraRowCount; )
	{
		const CameraRows rows = s_cameraRows[i];
		if (rows.first >= first + count || first >= rows.first + rows.count)
		{
			i++;
			continue;
		}
		for (u32 c = rows.first; c < rows.first + rows.count; c++)
			s_constants[GFXVK_VS].copied[c / 32] &= ~(1u << c % 32);
		s_cameraRows[i] = s_cameraRows[--s_cameraRowCount];
	}
}

void VkConstants_SetMatrix(u32 firstRegister, const float *values, u32 count, u32 kind)
{
	if (!kind || firstRegister + count > FLOAT_CONSTANTS)
	{
		VkConstants_Set(GFXVK_VS, firstRegister, values, count);
		return;
	}
	if (s_cameraFrame != gfxVk.frameNumber)
	{
		s_cameraFrame = gfxVk.frameNumber;
		s_cameraRowCount = 0;
	}
	const CameraRows rows = {firstRegister, count, kind};
	// as it nearly always is: the same place, for the next object
	for (u32 i = 0; i < s_cameraRowCount; i++)
	{
		if (memcmp(&s_cameraRows[i], &rows, sizeof(rows)))
			continue;
		SetRegisters(&s_constants[GFXVK_VS], firstRegister, values, count);
		return;
	}
	DropCameraRows(firstRegister, count);
	SetRegisters(&s_constants[GFXVK_VS], firstRegister, values, count);
	for (u32 c = firstRegister; c < firstRegister + count; c++)
		s_constants[GFXVK_VS].copied[c / 32] &= ~(1u << c % 32);
	s_cameraRows[s_cameraRowCount++] = rows;
}

void VkState_SetDepthBias(float bias, float slopeScaledBias)
{
	s_depthBias = bias;
	s_slopeScaledDepthBias = slopeScaledBias;
}

// Direct3D's sampler numbers as ours, the vertex shader's after the pixel shader's; SAMPLERS for one shaders can't read.
static u32 SamplerIndex(u32 sampler)
{
	if (sampler < PIXEL_SAMPLERS)
		return sampler;
	return sampler - 0x101 < VERTEX_SAMPLERS ? PIXEL_SAMPLERS + (sampler - 0x101) : (u32)SAMPLERS;
}

void VkState_SetTexture(u32 sampler, IDirect3DBaseTexture9 *base)
{
	const u32 index = SamplerIndex(sampler);
	VkTexture *texture = VkTextureOf(base);
	if (index == SAMPLERS || s_samplers[index].texture == texture)
		return;
	VkTexture *old = s_samplers[index].texture;
	if (texture)
		__atomic_add_fetch(&texture->references, 1, __ATOMIC_RELAXED);
	s_samplers[index].texture = texture;
	s_changedSamplers |= 1u << index;
	if (old)
		VkTexture_Release(old);
}

void VkState_SetSampler(u32 sampler, u32 decoded)
{
	const u32 index = SamplerIndex(sampler);
	if (index == SAMPLERS || s_samplers[index].decoded == decoded)
		return;
	s_samplers[index].decoded = decoded;
	s_changedSamplers |= 1u << index;
}

void VkState_SetMipBias(float bias)
{
	if (s_mipBias == bias)
		return;
	s_mipBias = bias;
	s_changedSamplers = ALL_SAMPLERS;
}

// ---- giving it to the device -----------------------------------------------------------------------------------
void VkDraw_Forget()
{
	s_given = false;
}

static void StartGiving(GfxDevice *device)
{
	if (s_given && s_givenFrame == gfxVk.frameNumber)
		return;
	s_given = true;
	s_givenFrame = gfxVk.frameNumber;
	s_changedSamplers = ALL_SAMPLERS;
	s_stateGiven = false;
	if (s_cameraFrame != gfxVk.frameNumber)
		s_cameraRowCount = 0;
	for (StageConstants &constants : s_constants)
	{
		memset(constants.copied, 0, sizeof(constants.copied));
		constants.buffer = VK_NULL_HANDLE;
	}
	device->SetPixelCenters(true);  // Direct3D 9's
}

bool VkDraw_RenderState(const u32 activeStateBits[2], u32 blends, bool pixelShader, const VkTexture *color,
	const VkTexture *depth, GfxVkD3d9RenderState *state)
{
	GfxVkD3d9_ReadStateBits(activeStateBits, blends, state->stateBits);
	if (!pixelShader)
		state->stateBits[0] &= ~0x18000000u;  // a pass for depth alone: without a shader, Vulkan would write undefined colour
	bool throughTarget = false;
	if (color)
	{
		const GfxVkD3d9Format *format = &color->format;
		state->targetAlphaMax = format->alphaMax;
		state->targetNoAlpha = format->noAlpha;
		// D3DRS_SRGBWRITEENABLE does nothing for a format that has no sRGB form (the float ones)
		if (format->srgbFormat == VK_FORMAT_UNDEFINED)
			state->stateBits[0] &= ~0x40000000u;
		throughTarget = GfxVkD3d9_SrgbThroughTarget(state->stateBits[0]) && color->image.srgbTargetView;
		state->srgbInShader = !throughTarget;
	}
	if (depth)
		state->depthSteps = depth->format.depthSteps;
	return throughTarget;
}

static bool GiveStates(GfxDevice *device, const GfxCmdBufState *state, bool pixelShader)
{
	const GfxRenderTarget *target = &gfxRenderTargets[state->renderTargetId];
	StateSource source = {};
	source.activeStateBits[0] = state->activeStateBits[0];
	source.activeStateBits[1] = state->activeStateBits[1];
	source.blends = state->refStateBits[0] & 0x700;
	source.pixelShader = pixelShader;
	source.depthBias = s_depthBias;
	source.slopeScaledDepthBias = s_slopeScaledDepthBias;
	source.color = VkTextureOf(target->color);
	source.depth = VkTextureOf(target->depthStencil);
	const StateSource *given = &s_givenState;
	if (s_stateGiven && given->activeStateBits[0] == source.activeStateBits[0]
		&& given->activeStateBits[1] == source.activeStateBits[1] && given->blends == source.blends
		&& given->pixelShader == source.pixelShader && given->color == source.color && given->depth == source.depth
		&& given->depthBias == source.depthBias && given->slopeScaledDepthBias == source.slopeScaledDepthBias)
		return true;

	GfxVkD3d9RenderState key = {};
	key.depthBias = source.depthBias;
	key.slopeScaledDepthBias = source.slopeScaledDepthBias;
	const bool throughTarget = VkDraw_RenderState(source.activeStateBits, source.blends, pixelShader, source.color,
		source.depth, &key);
	const GfxVkD3d9States *states = GfxVkD3d9_States(&key);
	if (!states)
		return false;
	device->SetSrgbWrite(throughTarget);
	device->SetRenderStates(states->blend, states->depthStencil, states->rasterizer, 0);  // the game's stencil reference
	device->SetPixelVariant(&states->pixelVariant);
	s_givenState = source;
	s_stateGiven = true;
	return true;
}

// The set of c0 to c<count - 1>.
static void FirstConstants(u32 count, u32 bits[CONSTANT_WORDS])
{
	for (u32 i = 0; i < CONSTANT_WORDS; i++)
		bits[i] = count >= i * 32 + 32 ? 0xFFFFFFFFu : count > i * 32 ? (1u << (count - i * 32)) - 1 : 0;
}

static bool GiveConstants(GfxDevice *device, GfxVkStage stage, const VkEngineShader *shader)
{
	if (!shader->floatConstants)
		return true;
	StageConstants *constants = &s_constants[stage];
	const u32 size = shader->floatConstants * 16;
	u32 missing = 0;
	for (u32 i = 0; i < CONSTANT_WORDS; i++)
		missing |= shader->readConstants[i] & ~constants->copied[i];
	const bool still = stage == GFXVK_VS && vkLatch.still && s_cameraRowCount;
	if (missing || still)
	{
		// The registers from c0 to the last one it reads, in a new place: draws already recorded read the old one. All of a
		// matrix the late latch turns, as each of its rows takes the others.
		u32 count = shader->floatConstants;
		const u32 cameraRowCount = stage == GFXVK_VS && !still ? s_cameraRowCount : 0;
		for (u32 i = 0; i < cameraRowCount; i++)
			if (s_cameraRows[i].first < shader->floatConstants && s_cameraRows[i].first + s_cameraRows[i].count > count)
				count = s_cameraRows[i].first + s_cameraRows[i].count;
		const VkDeviceSize alignment = gfxVk.properties.limits.minUniformBufferOffsetAlignment;
		GfxVkUpload upload;
		if (!GfxVkUpload_Alloc(count * 16, alignment > 16 ? alignment : 16, &upload))
			return false;
		memcpy(upload.data, constants->values, count * 16);
		constants->buffer = upload.buffer;
		constants->offset = upload.offset;
		FirstConstants(shader->floatConstants, constants->copied);
		for (u32 i = 0; i < cameraRowCount; i++)
		{
			const CameraRows *rows = &s_cameraRows[i];
			if (rows->first < shader->floatConstants && !VkLatch_Patch(upload.offset + rows->first * 16, rows->count, rows->kind))
				return false;
		}
		if (still)
			memset(constants->copied, 0, sizeof(constants->copied));  // this copy is for this draw only
	}
	device->SetConstants(stage, 0, constants->buffer, constants->offset, size);
	return true;
}

// The samplers a shader reads whose texture or states changed. b1 (the integer and boolean registers) needs nothing: the
// engine has no call that sets them, so they are Direct3D's initial 0, which is what an unbound slot reads.
static bool GiveSamplers(GfxDevice *device, GfxVkStage stage, u32 first, u32 changed)
{
	for (; changed; changed &= changed - 1)
	{
		const u32 slot = (u32)__builtin_ctz(changed);
		const SamplerSlot *from = &s_samplers[first + slot];
		VkTexture *texture = from->texture;
		// a cube map's faces end at their edges, whatever the addressing (each is filtered by itself, gfxVk.nonSeamlessCubes)
		const u32 clamped = texture && texture->image.viewType == VK_IMAGE_VIEW_TYPE_CUBE ? 0x3F00000 : 0;
		const VkSampler sampler = GfxVkD3d9_Sampler(from->decoded | clamped, s_mipBias,
			stage == GFXVK_PS && texture && texture->format.depth);
		if (!sampler)
			return false;
		device->SetSampler(stage, slot, sampler);
		// D3DSAMP_SRGBTEXTURE: the view, in Vulkan. It does nothing to a format without an sRGB form.
		GfxVkImage *image = texture ? &texture->image : nullptr;
		const bool srgb = from->decoded >> 26 & 1 && image && image->srgbTextureView;
		device->SetTexture(stage, slot, image, !image ? VK_NULL_HANDLE : srgb ? image->srgbTextureView : image->textureView);
	}
	return true;
}

// Models waiting to be drawn at once: their copies of the vertex shader's constants, in the frame's upload ring.
struct ModelRun
{
	const GfxCmdBufPrimState *prim;
	u32 baseIndex, triangles;
	u32 left;                      // models still to come, this run's included
	const VkEngineShader *shader;  // null: each is drawn as it comes
	GfxVkUpload constants;
	u32 count, capacity;
};

static bool GiveShader(GfxDevice *device, GfxVkStage stage, u32 firstSampler, const VkEngineShader *shader, const ModelRun *run)
{
	device->SetShader(stage, run ? shader->instanced : shader->shader);
	const u32 changed = s_changedSamplers >> firstSampler & shader->samplers;
	if (changed)
	{
		if (!GiveSamplers(device, stage, firstSampler, changed))
			return false;
		s_changedSamplers &= ~(changed << firstSampler);
	}
	if (!run)
		return GiveConstants(device, stage, shader);
	device->SetConstants(stage, 0, run->constants.buffer, run->constants.offset, (VkDeviceSize)run->count * shader->instanceStride * 16);
	return true;
}

// Everything but the vertices and indices. Null: the game is ending. `run`: the vertex constants are its models'.
static GfxDevice *GiveState(const GfxCmdBufState *state, const ModelRun *run = nullptr)
{
	GfxDevice *device = VkRecording();
	if (!device)
	{
		Fail("no frame can be recorded", gfxVk.error);
		return nullptr;
	}
	// 0xFFFFFFFF and ~0: R_InitCmdBufState's "unknown", which the engine replaces before it draws
	const MaterialVertexShader *vertexShader = state->vertexShader;
	const MaterialPixelShader *pixelShader = state->pixelShader;
	if (!vertexShader || (unsigned long long)pixelShader == 0xFFFFFFFFull || !state->prim.vertexDecl
		|| (unsigned long long)state->prim.vertexDecl == ~0ull || state->renderTargetId == 16)
	{
		Fail("a draw without a vertex shader, a vertex declaration or a render target", vertexShader ? vertexShader->name : nullptr);
		return nullptr;
	}
	// created for another renderer, or not at all (Load_CreateMaterialVertexShader)
	if (!vertexShader->vs || (pixelShader && !pixelShader->ps))
	{
		Fail("a draw with a shader that was never made", vertexShader->vs ? pixelShader->name : vertexShader->name);
		return nullptr;
	}
	StartGiving(device);
	if (pixelShader)
	{
		if (!GiveShader(device, GFXVK_PS, 0, VkShaderOf(pixelShader->ps), nullptr))
			goto failed;
	}
	else
	{
		device->SetShader(GFXVK_PS, nullptr);
	}
	if (!GiveShader(device, GFXVK_VS, PIXEL_SAMPLERS, VkShaderOf(vertexShader->vs), run) || !GiveStates(device, state, pixelShader))
		goto failed;
	device->SetVertexLayout(VkLayoutOf(state->prim.vertexDecl));
	return device;
failed:
	Fail("a draw's state", gfxVk.error);
	return nullptr;
}

static void GiveStreams(GfxDevice *device, const GfxCmdBufPrimState *prim, u32 first)
{
	const GfxVkVertexLayout *layout = VkLayoutOf(prim->vertexDecl);
	for (u32 i = first; i < layout->streamCount && i < 2; i++)
	{
		const GfxCmdBufPrimStream *stream = &prim->streams[i];
		const VkGeometryBuffer *buffer = VkBufferOf(stream->vb);
		if (buffer)
			device->SetVertexBuffer(i, buffer->current, buffer->currentOffset + stream->offset, stream->stride);
		else
			device->SetVertexBuffer(i, VK_NULL_HANDLE, 0, 0);  // every vertex reads zeros
	}
}

static const GfxCmdBufState *StateOf(const GfxCmdBufPrimState *prim)
{
	return (const GfxCmdBufState *)((const char *)prim - __builtin_offsetof(GfxCmdBufState, prim));
}

static void DrawIndexed(const GfxCmdBufPrimState *prim, u32 baseIndex, u32 triangles, const ModelRun *run)
{
	if (!triangles)
		return;
	GfxDevice *device = GiveState(StateOf(prim), run);
	if (!device)
		return;
	const VkGeometryBuffer *indices = VkBufferOf(prim->indexBuffer);
	if (!indices)
	{
		Fail("an indexed draw without an index buffer", StateOf(prim)->vertexShader->name);
		return;
	}
	GiveStreams(device, prim, 0);
	device->SetIndexBuffer(indices->current, indices->currentOffset, VK_INDEX_TYPE_UINT16);  // all of the engine's are
	device->SetTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
	const double spent = gfxVkPipelineStats.drawMs;
	if (!device->DrawIndexed(triangles * 3, run ? run->count : 1, baseIndex, 0, 0))
		Fail("a draw", gfxVk.error);
	if (gfxVkPipelineStats.drawMs != spent)
		VkPipelines_DrawWaited(StateOf(prim), gfxVkPipelineStats.drawMs - spent);
	vkLatch.still = false;
}

void VkDraw_Indexed(const GfxCmdBufPrimState *prim, u32 baseIndex, u32 triangles)
{
	DrawIndexed(prim, baseIndex, triangles, nullptr);
}

// ---- models at once -----------------------------------------------------------------------------------------------
static ModelRun s_run;

// Space for as many of the models left as one draw takes. None (a last one alone, or a full ring): they are drawn one by one.
static void StartRun(ModelRun *run)
{
	run->count = 0;
	run->capacity = run->left < run->shader->instances ? run->left : run->shader->instances;
	if (run->capacity < 2 || !VkRecording()  // starts the frame, whose ring it is
		|| !GfxVkUpload_Alloc((VkDeviceSize)run->capacity * run->shader->instanceStride * 16,
			gfxVk.properties.limits.minUniformBufferOffsetAlignment, &run->constants))
		run->shader = nullptr;
}

void VkDraw_ModelsBegin(const GfxCmdBufPrimState *prim, u32 baseIndex, u32 triangles, u32 models)
{
	const MaterialVertexShader *vertexShader = StateOf(prim)->vertexShader;
	s_run = {prim, baseIndex, triangles, models};
	// (what moves with the player's weapon has constants of its own: GiveConstants)
	if (models < 2 || !triangles || vkLatch.still || !r_vkModelInstancing || !r_vkModelInstancing->current.enabled || !vertexShader || !vertexShader->vs)
		return;
	const VkEngineShader *shader = VkShaderOf(vertexShader->vs);
	if (!shader->instanced)
		return;
	s_run.shader = shader;
	StartRun(&s_run);
}

void VkDraw_Model()
{
	ModelRun *run = &s_run;
	if (!run->shader)
	{
		VkDraw_Indexed(run->prim, run->baseIndex, run->triangles);
		return;
	}
	const u32 size = run->shader->instanceStride * 16, at = run->count++ * size;
	memcpy((u8 *)run->constants.data + at, s_constants[GFXVK_VS].values, size);
	if (s_cameraFrame == gfxVk.frameNumber)
		for (u32 i = 0; i < s_cameraRowCount; i++)
		{
			const CameraRows *rows = &s_cameraRows[i];
			if (rows->first < run->shader->floatConstants
				&& !VkLatch_Patch(run->constants.offset + at + rows->first * 16, rows->count, rows->kind))
				Fail("a model's matrices", gfxVk.error);
		}
	run->left--;
	if (run->count < run->capacity)
		return;
	DrawIndexed(run->prim, run->baseIndex, run->triangles, run);
	vkDrawStats.modelDraws++;
	vkDrawStats.models += run->count;
	StartRun(run);
}

void VkDraw_ModelsEnd()
{
	if (s_run.shader && s_run.count)  // fewer came than were promised
		DrawIndexed(s_run.prim, s_run.baseIndex, s_run.triangles, &s_run);
	s_run = {};
}

void VkDraw_Up(const GfxCmdBufPrimState *prim, u32 d3dPrimitiveType, u32 primitives, const void *vertices, u32 stride)
{
	// D3DPT_POINTLIST to _TRIANGLEFAN: the vertices each primitive takes, and those the first takes on top
	static const struct { u8 topology, each, first; } types[7] = {{},
		{VK_PRIMITIVE_TOPOLOGY_POINT_LIST, 1, 0}, {VK_PRIMITIVE_TOPOLOGY_LINE_LIST, 2, 0}, {VK_PRIMITIVE_TOPOLOGY_LINE_STRIP, 1, 1},
		{VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, 3, 0}, {VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, 1, 2},
		{VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN, 1, 2}};
	if (!primitives || d3dPrimitiveType < 1 || d3dPrimitiveType > 6)
		return;  // D3DERR_INVALIDCALL
	GfxDevice *device = GiveState(StateOf(prim));
	if (!device)
		return;
	const u32 count = primitives * types[d3dPrimitiveType].each + types[d3dPrimitiveType].first;
	GfxVkUpload upload;
	if (!GfxVkUpload_Alloc((VkDeviceSize)count * stride, 16, &upload))
	{
		Fail("a draw's vertices", gfxVk.error);
		return;
	}
	memcpy(upload.data, vertices, (size_t)count * stride);
	GiveStreams(device, prim, 1);
	device->SetVertexBuffer(0, upload.buffer, upload.offset, stride);
	device->SetTopology((VkPrimitiveTopology)types[d3dPrimitiveType].topology);
	const double spent = gfxVkPipelineStats.drawMs;
	if (!device->Draw(count, 1, 0, 0))
		Fail("a draw", gfxVk.error);
	if (gfxVkPipelineStats.drawMs != spent)
		VkPipelines_DrawWaited(StateOf(prim), gfxVkPipelineStats.drawMs - spent);
}

// ---- shaders and vertex layouts -------------------------------------------------------------------------------
// The loading threads make these while the render thread draws with others. The zones of one map hold thousands of shaders,
// many of them the same program under other names, and the next map's most of them again, so each program is made once and
// kept: its pipelines, the slow part of a first draw, are then still there too.
struct ShaderEntry
{
	u64 hash[2];
	VkEngineShader shader;
};

enum { SHADER_TABLE = 32768, MAX_LAYOUTS = 1024 };  // slots, a power of two, filled to at most half (the game has 5,168)

static ShaderEntry *s_shaders[SHADER_TABLE];
static u32 s_shaderCount;
static double s_shaderMs;             // spent making them, by all threads together
static const GfxVkVertexLayout *s_layouts[MAX_LAYOUTS];
static u32 s_layoutCount;
static volatile char s_lock;

static void Lock()
{
	while (__atomic_test_and_set(&s_lock, __ATOMIC_ACQUIRE))
		;
}

static void Unlock()
{
	__atomic_clear(&s_lock, __ATOMIC_RELEASE);
}

// 128 bits, so two programs of a game never share one.
static void HashProgram(const u32 *program, u32 tokens, u64 hash[2])
{
	u64 a = 0x9E3779B97F4A7C15ull ^ tokens, b = 0xC2B2AE3D27D4EB4Full + tokens;
	for (u32 i = 0; i < tokens; i++)
	{
		a = (a ^ program[i]) * 0xFF51AFD7ED558CCDull;
		a ^= a >> 32;
		b = (b + program[i]) * 0xC4CEB9FE1A85EC53ull;
		b ^= b >> 29;
	}
	hash[0] = a;
	hash[1] = b;
}

// The program's entry, or the free slot for it. The lock is held. (128 bits tell programs apart without `tokens`, which
// they were started from.)
static ShaderEntry **FindShader(const u64 hash[2])
{
	u32 slot = (u32)hash[0] & (SHADER_TABLE - 1);
	for (; s_shaders[slot]; slot = (slot + 1) & (SHADER_TABLE - 1))
	{
		const ShaderEntry *entry = s_shaders[slot];
		if (entry->hash[0] == hash[0] && entry->hash[1] == hash[1])
			break;
	}
	return &s_shaders[slot];
}

// A variant's identity from its program's, and back.
static const u64 s_instancedMark[2] = {0x9A3C6E51D70B8F24ull, 0x5D1E92C7463FA8B0ull};

// The variant of a vertex shader that draws several models. Without it they are drawn one by one.
static void MakeInstanced(VkEngineShader *shader, const u32 *program, u32 tokens, GfxVkSm3Options options)
{
	// A matrix the late latch turns is turned whole, and its last rows may be past the last register the shader reads: each
	// copy has room for them.
	u32 stride = shader->floatConstants + 3;
	if (stride > FLOAT_CONSTANTS)
		stride = FLOAT_CONSTANTS;
	u32 copies = gfxVk.properties.limits.maxUniformBufferRange / (stride * 16);
	if (copies > MAX_INSTANCES)
		copies = MAX_INSTANCES;
	if (copies < 2)
		return;
	options.constantCopies = copies;
	options.constantStride = stride;
	GfxVkSm3Shader converted;
	if (GfxVkSm3_Convert(program, tokens, &options, &converted) && (shader->instanced = GfxVkShader_CreateSm3(&converted)))
	{
		shader->instances = copies;
		shader->instanceStride = stride;
		for (u32 i = 0; i < 2; i++)
			shader->instanced->identity[i] = shader->shader->identity[i] ^ s_instancedMark[i];
	}
	GfxVkSm3_Free(&converted);
}

VkEngineShader *VkShader_Create(GfxVkStage stage, const u32 *program, u32 tokens, const char *name)
{
	u64 hash[2];
	HashProgram(program, tokens, hash);
	Lock();
	ShaderEntry *found = *FindShader(hash);
	Unlock();
	if (!found)
	{
		const double start = GfxVkPlatform_Milliseconds();
		GfxVkSm3Options options = {};
		options.preserveInfNan = gfxVk.preserveInfNan;
		options.flushDenormals = gfxVk.flushDenormals;
		GfxVkSm3Shader converted;
		const char *why = nullptr;
		ShaderEntry *made = nullptr;
		if (!GfxVkSm3_Convert(program, tokens, &options, &converted))
			why = converted.error;
		else if (!(made = (ShaderEntry *)GfxVkPlatform_Alloc(sizeof(ShaderEntry))))
			why = "out of memory";
		else if (!(made->shader.shader = GfxVkShader_CreateSm3(&converted)))
			why = gfxVk.error;
		else if (converted.colorOutputs == 1 && !GfxVkShader_KeepForWide(made->shader.shader, program, tokens, &options))
			why = "out of memory";
		if (why)
		{
			Com_Error(ERR_FATAL, "\x15" "Vulkan: couldn't make the shader %s: %s", name, why);
			GfxVkSm3_Free(&converted);
			GfxVkPlatform_Free(made);
			return nullptr;
		}
		made->hash[0] = hash[0];
		made->hash[1] = hash[1];
		made->shader.shader->identity[0] = hash[0];
		made->shader.shader->identity[1] = hash[1];
		made->shader.floatConstants = converted.floatConstantCount;
		FirstConstants(converted.floatConstantCount, made->shader.readConstants);
		for (u32 i = 0; i < CONSTANT_WORDS && !converted.floatConstantsRelative; i++)
			made->shader.readConstants[i] = converted.floatConstants[i];
		made->shader.intConstants = converted.intConstants || converted.boolConstants;
		made->shader.samplers = converted.samplers;
		if (stage == GFXVK_VS && converted.floatConstantCount)
			MakeInstanced(&made->shader, program, tokens, options);
		GfxVkSm3_Free(&converted);

		Lock();
		ShaderEntry **slot = FindShader(hash);
		const bool full = s_shaderCount >= SHADER_TABLE / 2;
		s_shaderMs += GfxVkPlatform_Milliseconds() - start;
		found = *slot;  // another thread may have made it meanwhile
		if (!found && !full)
		{
			found = *slot = made;
			s_shaderCount++;
		}
		Unlock();
		if (found != made)
		{
			GfxVkShader_Destroy(made->shader.shader);
			if (made->shader.instanced)
				GfxVkShader_Destroy(made->shader.instanced);
			GfxVkPlatform_Free(made);
		}
		else
		{
			VkPipelines_ShaderMade(found->shader.shader);
			if (found->shader.instanced)
				VkPipelines_ShaderMade(found->shader.instanced);
		}
	}
	if (!found || found->shader.shader->stage != stage)
	{
		Com_Error(ERR_FATAL, "\x15" "Vulkan: couldn't make the shader %s: %s", name,
			found ? "it is for the other stage" : "too many different shaders");
		return nullptr;
	}
	return &found->shader;
}

u32 VkShader_Count(double *milliseconds)
{
	Lock();
	const u32 count = s_shaderCount;
	*milliseconds = s_shaderMs;
	Unlock();
	return count;
}

const GfxVkShader *VkShader_Find(const u64 hash[2])
{
	const u64 instanced[2] = {hash[0] ^ s_instancedMark[0], hash[1] ^ s_instancedMark[1]};
	Lock();
	const ShaderEntry *found = *FindShader(hash), *several = found ? nullptr : *FindShader(instanced);
	Unlock();
	return found ? found->shader.shader : several ? several->shader.instanced : nullptr;
}

const GfxVkVertexLayout *VkLayout_Shared(const GfxVkVertexLayout *description)
{
	const GfxVkVertexLayout &layout = *description;
	const size_t skip = sizeof(layout.id);
	const GfxVkVertexLayout *found = nullptr;
	Lock();
	for (u32 i = 0; i < s_layoutCount && !found; i++)
		if (!memcmp((const char *)s_layouts[i] + skip, (const char *)&layout + skip, sizeof(layout) - skip))
			found = s_layouts[i];
	if (!found && s_layoutCount < MAX_LAYOUTS && (found = GfxVkVertexLayout_Create(&layout)))
		s_layouts[s_layoutCount++] = found;
	Unlock();
	return found;
}

const GfxVkVertexLayout *VkLayout_Create(const D3DVERTEXELEMENT9 *elements)
{
	GfxVkVertexLayout layout;
	if (!GfxVkD3d9_VertexLayout(elements, &layout))
	{
		Fail("couldn't make a vertex declaration", gfxVk.error);
		return nullptr;
	}
	const GfxVkVertexLayout *found = VkLayout_Shared(&layout);
	if (!found)
		Fail("couldn't make a vertex declaration", "too many different ones, or out of memory");
	return found;
}

void VkDraw_Shutdown()
{
	VkPipelines_Stop();  // its threads use the shaders and layouts
	for (SamplerSlot &slot : s_samplers)
		if (slot.texture)
			VkTexture_Release(slot.texture);
	memset(s_samplers, 0, sizeof(s_samplers));
	memset(s_constants, 0, sizeof(s_constants));
	s_mipBias = s_depthBias = s_slopeScaledDepthBias = 0.0f;
	s_given = false;
	for (ShaderEntry *&entry : s_shaders)
	{
		if (!entry)
			continue;
		GfxVkShader_Destroy(entry->shader.shader);
		if (entry->shader.instanced)
			GfxVkShader_Destroy(entry->shader.instanced);
		GfxVkPlatform_Free(entry);
		entry = nullptr;
	}
	s_shaderCount = 0;
	s_shaderMs = 0.0;
	for (u32 i = 0; i < s_layoutCount; i++)
		GfxVkPlatform_Free((void *)s_layouts[i]);
	s_layoutCount = 0;
}
