// sources: vk_draw.cpp vk_state.cpp
// Whole draws (vk_draw.cpp) through the engine's structures, with Direct3D 9 shaders: every pixel compared with what
// Direct3D 9's rules give for it, worked out here. And what a draw costs: a repeated one must make and bind nothing.
//
// The frame, the target and the resources belong to other files; small ones are made here.
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <string.h>

#include <string>
#include <vector>

#include "check.h"
#include "gfx_d3d/d3d9_vertex_element.h"
#include "gfx_d3d/r_init.h"
#include "qcommon/dvar.h"
#include "universal/q_shared.h"
#include "vk_pipelines.h"
#include "../sm3_asm.cpp"

// ---- the exe's side ------------------------------------------------------------------------------------------------
GfxRenderTarget gfxRenderTargets[17];
GfxCmdBufState gfxCmdBufState;
DxGlobals dx;
unsigned int s_decodeSamplerFilterState[32];
unsigned int data_144432698 = 16, data_14443269C = 4;
bool g_slopeScaleDepthBias = true;
static dvar_t s_scale, s_bias, s_biasMult;
const dvar_t *r_polygonOffsetScale = &s_scale, *r_polygonOffsetBias = &s_bias, *r_polygonOffsetBiasMult = &s_biasMult;
void R_Set3D(GfxCmdBufSourceState *) {}
void R_GetViewport(const GfxCmdBufSourceState *, GfxViewport *) {}
void R_SetViewport(GfxCmdBufState *, const GfxViewport *) {}
void R_UpdateViewport(GfxCmdBufSourceState *, const GfxViewport *) {}

// vk_pipelines.cpp's side, which test_pipelines.cpp tests
void VkPipelines_ShaderMade(const GfxVkShader *) {}
void VkPipelines_DrawWaited(const GfxCmdBufState *, double) {}
void VkPipelines_Stop() {}

static std::string s_error;
void Com_Error(errorParm_t code, const char *format, ...)
{
	char text[512];
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	CHECK(code == ERR_FATAL, "not fatal: %s", text);
	s_error = text;
}

extern "C" void Vk_R_InitCmdBufState(GfxCmdBufState *state);
extern "C" void Vk_R_ChangeState_0(GfxCmdBufState *state, unsigned int stateBits0);
extern "C" void Vk_R_ChangeState_1(GfxCmdBufState *state, unsigned int stateBits1);
extern "C" void Vk_R_SetSampler(GfxCmdBufContext context, unsigned int sampler, unsigned char samplerState, const GfxImage *image);
extern "C" void Vk_R_DisableSampler(GfxCmdBufState *state, unsigned int sampler);
extern "C" void Vk_R_SetStreamSource(GfxCmdBufPrimState *state, IDirect3DVertexBuffer9 *vb, unsigned int offset, unsigned int stride);
extern "C" void Vk_R_DrawIndexedPrimitive(GfxCmdBufPrimState *state, const GfxDrawPrimArgs *args);

// ---- the frame and the resources --------------------------------------------------------------------------------
enum { SIZE = 64 };
static GfxDevice s_device;
static VkCommandBuffer s_cmd;
static VkTexture s_color, s_depth;
static GfxVkBuffer s_readback;
static u8 (*s_pixels)[SIZE][4];  // after EndFrame: blue, green, red, alpha

GfxDevice *VkRecording()
{
	if (!s_cmd)
	{
		s_cmd = GfxVk_BeginFrame();
		s_device.Begin(s_cmd);
		GfxVkImage *targets[1] = {&s_color.image};
		s_device.SetRenderTargets(1, targets, &s_depth.image);
		const int full[4] = {0, 0, SIZE, SIZE};
		s_device.SetViewport(full, 0, 1);
		s_device.SetScissor(full);
	}
	return &s_device;
}

static int s_released;
void VkTexture_Release(VkTexture *texture)
{
	texture->references--;
	s_released++;
}

static VkTexture MakeTexture(u32 d3dFormat, u32 width, u32 height, u32 usage, bool cube = false)
{
	VkTexture texture = {};
	texture.d3dFormat = d3dFormat;
	texture.references = 1;
	CHECK(GfxVkD3d9_Format(d3dFormat, &texture.format), "format %x", d3dFormat);
	GfxVkImageParms parms = {};
	parms.format = texture.format.format;
	parms.width = width;
	parms.height = height;
	parms.depth = parms.mipLevels = 1;
	parms.arrayLayers = cube ? 6 : 1;
	parms.cube = cube;
	parms.samples = VK_SAMPLE_COUNT_1_BIT;
	parms.components = texture.format.components;
	parms.srgbTextureFormat = texture.format.srgbFormat;
	parms.usage = usage | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	if (usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)
		parms.srgbTargetFormat = texture.format.srgbFormat;
	CHECK(GfxVkImage_Create(&texture.image, &parms), "image: %s", gfxVk.error);
	return texture;
}

static void Fill(VkTexture *texture, const void *texels, u32 bytes)
{
	GfxVkUpload upload;
	VkRecording()->EndPass();
	CHECK(GfxVkUpload_Alloc(bytes, 16, &upload), "%s", gfxVk.error);
	memcpy(upload.data, texels, bytes);
	GfxVkImage_Transition(s_cmd, &texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	VkBufferImageCopy copy = {};
	copy.bufferOffset = upload.offset;
	copy.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, texture->image.arrayLayers};
	copy.imageExtent = texture->image.extent;
	vk.CmdCopyBufferToImage(s_cmd, upload.buffer, texture->image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
	GfxVkImage_Transition(s_cmd, &texture->image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

static VkGeometryBuffer MakeBuffer(const void *data, u32 size)
{
	VkGeometryBuffer buffer = {};
	CHECK(GfxVkBuffer_Create(&buffer.buffer, size, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, true),
		"buffer: %s", gfxVk.error);
	memcpy(buffer.buffer.allocation.mapped, data, size);
	buffer.current = buffer.buffer.buffer;
	buffer.size = size;
	return buffer;
}

static void EndFrame()
{
	VkRecording()->CopyImageToBuffer(&s_color.image, &s_readback);
	s_device.End();
	s_cmd = VK_NULL_HANDLE;
	CHECK(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);
	vk.DeviceWaitIdle(gfxVk.device);
	s_pixels = (u8(*)[SIZE][4])s_readback.allocation.mapped;
}

static void Clear(float depth = 1.0f)
{
	const float black[4] = {};
	VkRecording()->ClearColor(&s_color.image, black);
	VkRecording()->ClearDepthStencil(&s_depth.image, true, depth, true, 0);
}

// ---- drawing -------------------------------------------------------------------------------------------------------
// Words of a state that draws whatever is there (d3d9_state.h's fields).
enum : u32 { PLAIN = 0x18004800, NO_DEPTH = 2, SRGB = 0x40000000, BLEND_ADD = 0x122, ALPHA_GE_128 = 0x3000 };

struct Vertex
{
	float position[4];
	float value[4];                // texcoord0
};

static VkEngineShader *Shader(GfxVkStage stage, const char *text)
{
	std::string error;
	const std::vector<u32> tokens = Sm3_Assemble(text, &error);
	CHECK(!tokens.empty(), "%s: %s", text, error.c_str());
	return VkShader_Create(stage, tokens.data(), (u32)tokens.size(), "a test's shader");
}

static MaterialVertexShader VertexShader(const char *text)
{
	MaterialVertexShader shader = {};
	shader.name = "a vertex shader";
	shader.vs = (IDirect3DVertexShader9 *)Shader(GFXVK_VS, text);
	return shader;
}

static MaterialPixelShader PixelShader(const char *text)
{
	MaterialPixelShader shader = {};
	shader.name = "a pixel shader";
	shader.ps = (IDirect3DPixelShader9 *)Shader(GFXVK_PS, text);
	return shader;
}

static MaterialVertexShader s_plainVs;
static MaterialPixelShader s_valuePs, s_constantPs;
static const GfxVkVertexLayout *s_layout;
static GfxCmdBufState *const s_state = &gfxCmdBufState;

static void Use(const MaterialVertexShader *vs, const MaterialPixelShader *ps)
{
	s_state->vertexShader = vs;
	s_state->pixelShader = ps;
}

static void States(u32 bits0, u32 bits1)  // R_SetupPass's part
{
	Vk_R_ChangeState_0(s_state, bits0);
	s_state->refStateBits[0] = bits0;
	Vk_R_ChangeState_1(s_state, bits1);
	s_state->refStateBits[1] = bits1;
}

// Direct3D 9's viewport the other way: the clip space position of a place on the screen.
static float ClipX(float x) { return x / SIZE * 2 - 1; }
static float ClipY(float y) { return 1 - y / SIZE * 2; }

static void Quad(float x0, float y0, float x1, float y1, float z, const float *a, const float *b, Vertex out[4])
{
	for (u32 i = 0; i < 4; i++)
	{
		const float value[4] = {i & 1 ? b[0] : a[0], i & 2 ? b[1] : a[1], a[2], a[3]};
		out[i] = {{ClipX(i & 1 ? x1 : x0), ClipY(i & 2 ? y1 : y0), z, 1}, {}};
		memcpy(out[i].value, value, 16);
	}
}

static void DrawQuad(float x0, float y0, float x1, float y1, float z, const float *a, const float *b)
{
	Vertex v[4];
	Quad(x0, y0, x1, y1, z, a, b, v);
	VkDraw_Up(&s_state->prim, 5, 2, v, sizeof(Vertex));
}

// The n-th cell of 4 x 4 pixels, filled; `value` is texcoord0.
static void DrawCell(u32 n, const float *value, float z = 0.5f)
{
	const float x = (float)(n % 16 * 4), y = (float)(n / 16 * 4);
	DrawQuad(x, y, x + 4, y + 4, z, value, value);
}

static void ExpectCell(u32 n, const float *rgba, const char *what)
{
	for (u32 i = 0; i < 16; i++)
	{
		const u8 *got = s_pixels[n / 16 * 4 + i / 4][n % 16 * 4 + i % 4];
		const float want[4] = {rgba[2], rgba[1], rgba[0], rgba[3]};
		for (u32 k = 0; k < 4; k++)
			CHECK(fabsf(got[k] - want[k] * 255) < 0.51f, "%s, cell %u pixel %u: %c is %u, expected %g", what, n, i, "bgra"[k], got[k],
				want[k] * 255);
	}
}

// ---- the float registers --------------------------------------------------------------------------------------------
static u32 s_random = 1;
static u32 Random(u32 count)
{
	s_random ^= s_random << 13;
	s_random ^= s_random >> 17;
	s_random ^= s_random << 5;
	return s_random % count;
}

static void TestConstants()
{
	// Pairs of shaders that read different registers of each stage, some through a0. A model of the registers follows every
	// write, whatever is drawn, over several frames.
	const MaterialVertexShader vs[3] = {
		VertexShader("vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_position o0\ndcl_texcoord0 o1\nmov o0, v0\nmov o1, c4\n"),
		VertexShader("vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_position o0\ndcl_texcoord0 o1\nmov o0, v0\nadd o1, c0, c70\n"),
		VertexShader("vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_position o0\ndcl_texcoord0 o1\nmov o0, v0\nmova a0.x, v1.x\n"
			"mov o1, c[a0.x + 8]\n")};
	const MaterialPixelShader ps[3] = {
		PixelShader("ps_3_0\ndcl_texcoord0 v0\nmov oC0, v0\n"),
		PixelShader("ps_3_0\ndcl_texcoord0 v0\nadd oC0, v0, c0\n"),
		PixelShader("ps_3_0\ndcl_texcoord0 v0\nadd r0, v0, c33\nadd oC0, r0, c200\n")};
	CHECK(VkShaderOf(vs[0].vs)->floatConstants == 5 && VkShaderOf(vs[2].vs)->floatConstants == 256, "constants read: %u, %u",
		VkShaderOf(vs[0].vs)->floatConstants, VkShaderOf(vs[2].vs)->floatConstants);
	static float model[2][256][4];
	float expected[256][4];
	States(PLAIN, NO_DEPTH);
	for (u32 frame = 0; frame < 3; frame++)
	{
		Clear();
		for (u32 n = 0; n < 256; n++)
		{
			for (u32 write = Random(4); write; write--)
			{
				static const u32 interesting[2][8] = {{4, 0, 70, 8, 9, 40, 255, 31}, {0, 33, 200, 1, 32, 223, 34, 100}};
				const u32 stage = Random(2), count = 1 + Random(4);
				u32 first = interesting[stage][Random(8)];
				if (first + count > 256)
					first = 256 - count;
				float values[4][4];
				for (auto &value : values)
					for (float &v : value)
						v = (float)Random(64) / 256;  // four of them add up to less than 1
				VkConstants_Set(stage ? GFXVK_PS : GFXVK_VS, first, values[0], count);
				memcpy(model[stage][first], values, count * 16);
			}
			const u32 v = Random(3), p = Random(3), relative = Random(3) == 0 ? 247 : Random(40);
			Use(&vs[v], &ps[p]);
			const float value[4] = {(float)relative, 0, 0, 0};
			DrawCell(n, value);
			for (u32 k = 0; k < 4; k++)
			{
				float sum = v == 0 ? model[0][4][k] : v == 1 ? model[0][0][k] + model[0][70][k] : model[0][8 + relative][k];
				sum += p == 0 ? 0 : p == 1 ? model[1][0][k] : model[1][33][k] + model[1][200][k];
				expected[n][k] = sum;
			}
		}
		EndFrame();
		for (u32 n = 0; n < 256; n++)
			ExpectCell(n, expected[n], "constants");
	}
	printf("float registers: 768 draws\n");
}

// ---- what a draw costs ----------------------------------------------------------------------------------------------
struct Cost
{
	u32 pipelines, binds, sets, passes;
	VkDeviceSize uploaded;
};

static Cost Now()
{
	return {GfxVkPipelines_Count(), s_device.pipelineBinds, s_device.descriptorSets, s_device.renderPasses,
		gfxVk.frames[gfxVk.frame].uploadUsed};
}

static void ExpectCost(const Cost &before, u32 pipelines, u32 sets, bool uploads, const char *what)
{
	const Cost now = Now();
	CHECK(now.pipelines - before.pipelines == pipelines && now.binds - before.binds <= pipelines, "%s: %u pipelines made, %u bound",
		what, now.pipelines - before.pipelines, now.binds - before.binds);
	CHECK(now.sets - before.sets == sets, "%s: %u descriptor sets", what, now.sets - before.sets);
	CHECK(now.passes == before.passes, "%s: %u render passes", what, now.passes - before.passes);
	CHECK((now.uploaded != before.uploaded) == uploads, "%s: %u bytes uploaded", what, (u32)(now.uploaded - before.uploaded));
}

static const u16 s_quadIndices[6] = {0, 1, 2, 2, 1, 3};

// ---- models at once -------------------------------------------------------------------------------------------------
static void TestModels()
{
	// Each cell a model: moved by c9, coloured by c40, or by a register picked through a0. Runs of every length up to more
	// than a draw takes, each followed by ordinary draws, must leave the pixels separate draws leave.
	const MaterialVertexShader vs[3] = {
		VertexShader("vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_position o0\ndcl_texcoord0 o1\nadd o0, v0, c9\nadd o1, v1, c40\n"),
		VertexShader("vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_position o0\ndcl_texcoord0 o1\nadd o0, v0, c9\nmova a0.x, c3.x\n"
			"add o1, v1, c[a0.x + 8]\n"),
		VertexShader("vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_position o0\ndcl_texcoord0 o1\nmov o0, v0\nmov o1, v1\n")};
	const MaterialPixelShader ps = PixelShader("ps_3_0\ndcl_texcoord0 v0\nadd oC0, v0, c1\n");
	CHECK(VkShaderOf(vs[0].vs)->instances == 64 && VkShaderOf(vs[1].vs)->instances >= 4 && !VkShaderOf(vs[2].vs)->instanced,
		"instances: %u, %u, %u", VkShaderOf(vs[0].vs)->instances, VkShaderOf(vs[1].vs)->instances, VkShaderOf(vs[2].vs)->instances);
	static dvar_t setting;
	r_vkModelInstancing = &setting;
	Vertex v[4];
	const float zero[4] = {}, tint[4] = {0.125f, 0, 0.25f, 0};
	Quad(0, 0, 4, 4, 0.5f, zero, zero, v);
	VkGeometryBuffer vb = MakeBuffer(v, sizeof(v)), ib = MakeBuffer(s_quadIndices, sizeof(s_quadIndices));
	States(PLAIN, NO_DEPTH);
	Vk_R_SetStreamSource(&s_state->prim, (IDirect3DVertexBuffer9 *)&vb, 0, sizeof(Vertex));
	s_state->prim.indexBuffer = (IDirect3DIndexBuffer9 *)&ib;
	static u8 separate[SIZE][SIZE][4];
	const u32 seed = s_random;
	for (u32 on = 0; on < 2; on++)
	{
		setting.current.enabled = on;
		s_random = seed;
		Clear();
		VkConstants_Set(GFXVK_PS, 1, tint, 1);
		const u32 before = s_device.drawCount;
		vkDrawStats = {};
		u32 ordinary = 0;
		for (u32 cell = 0; cell < 1024;)  // each cell drawn four times: the last model in a run wins
		{
			const u32 which = Random(2), models = 1 + Random(cell < 400 ? 12 : 200);
			Use(&vs[which], &ps);
			VkDraw_ModelsBegin(&s_state->prim, 0, 2, models);
			for (u32 i = 0; i < models; i++, cell++)
			{
				const float at[4] = {(float)(cell % 16 * 8) / SIZE, -(float)(cell / 16 % 16 * 8) / SIZE, 0, 0}, pick[4] = {(float)Random(200)};
				const float value[4] = {(float)Random(64) / 128, (float)Random(64) / 128, (float)Random(64) / 128, 0.5f};
				VkConstants_Set(GFXVK_VS, 9, at, 1);
				VkConstants_Set(GFXVK_VS, 3, pick, 1);
				VkConstants_Set(GFXVK_VS, which ? 8 + (u32)pick[0] : 40, value, 1);
				if (which)  // it may have been the register the place is in
					VkConstants_Set(GFXVK_VS, 9, at, 1), VkConstants_Set(GFXVK_VS, 3, pick, 1);
				VkDraw_Model();
			}
			VkDraw_ModelsEnd();
			if (Random(2))
			{
				VkDraw_Indexed(&s_state->prim, 0, 2);  // the last one again: the shader's own constants are back
				ordinary++;
			}
		}
		const u32 draws = s_device.drawCount - before - ordinary;
		CHECK(on ? vkDrawStats.models > 900 && draws < 200 : !vkDrawStats.models && draws >= 1024, "%u draws, %u of the models in %u",
			draws, (u32)vkDrawStats.models, (u32)vkDrawStats.modelDraws);
		if (on)
			printf("models: 1024 or more in %u draws\n", draws);
		EndFrame();
		if (!on)
			memcpy(separate, s_pixels, sizeof(separate));
		else
			CHECK(!memcmp(separate, s_pixels, sizeof(separate)), "models drawn at once differ from separate draws");
	}
	u32 colours = 0;
	for (u32 n = 1; n < 256; n++)
		colours += memcmp(separate[n / 16 * 4][n % 16 * 4], separate[0][0], 4) != 0;
	CHECK(colours > 200, "the models all look alike");
	GfxVkBuffer_Destroy(&vb.buffer);
	GfxVkBuffer_Destroy(&ib.buffer);
	Vk_R_SetStreamSource(&s_state->prim, nullptr, 0, 0);
	s_state->prim.indexBuffer = nullptr;
	r_vkModelInstancing = nullptr;
}

static void TestCost()
{
	MaterialPixelShader ps = PixelShader("ps_3_0\ndcl_texcoord0 v0\ndcl_2d s0\ntexld r0, v0, s0\nmul r0, r0, c2\nadd oC0, r0, c5\n");
	MaterialVertexShader vs = VertexShader("vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_position o0\ndcl_texcoord0 o1\n"
		"mov r0, v0\nadd r0.xy, v0, c9\nmov o0, r0\nmov o1, v1\n");
	const u32 white[4] = {0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF};
	VkTexture textures[2] = {MakeTexture(0x15, 2, 2, VK_IMAGE_USAGE_SAMPLED_BIT), MakeTexture(0x15, 2, 2, VK_IMAGE_USAGE_SAMPLED_BIT)};
	Clear();
	Fill(&textures[0], white, 16);
	Fill(&textures[1], white, 16);
	Vertex v[4];
	const float zero[4] = {};
	Quad(0, 0, 4, 4, 0.5f, zero, zero, v);
	VkGeometryBuffer vb = MakeBuffer(v, sizeof(v)), ib = MakeBuffer(s_quadIndices, sizeof(s_quadIndices));
	GfxImage images[2] = {};
	images[0].texture = (IDirect3DBaseTexture9 *)&textures[0];
	images[1].texture = (IDirect3DBaseTexture9 *)&textures[1];
	const GfxCmdBufContext context = {nullptr, s_state};
	const float half[4] = {0.5f, 0.25f, 0.75f, 1}, quarter[4] = {0.25f, 0.25f, 0.25f, 0};
	const float offsets[8][4] = {{0}, {8.0f / SIZE}, {16.0f / SIZE}, {24.0f / SIZE}, {32.0f / SIZE}, {40.0f / SIZE}, {48.0f / SIZE},
		{56.0f / SIZE}};
	const GfxDrawPrimArgs args = {4, 2, 0};
	const auto draw = [&] { Vk_R_DrawIndexedPrimitive(&s_state->prim, &args); };
	States(PLAIN, NO_DEPTH);
	Use(&vs, &ps);
	Vk_R_SetSampler(context, 0, 1, &images[0]);
	VkConstants_Set(GFXVK_PS, 2, half, 1);
	VkConstants_Set(GFXVK_PS, 5, zero, 1);
	VkConstants_Set(GFXVK_VS, 9, offsets[0], 1);
	Vk_R_SetStreamSource(&s_state->prim, (IDirect3DVertexBuffer9 *)&vb, 0, sizeof(Vertex));
	s_state->prim.indexBuffer = (IDirect3DIndexBuffer9 *)&ib;
	draw();

	Cost before = Now();
	for (u32 i = 0; i < 10; i++)
	{
		// everything set again to what it is, as a second material of the same kind does
		Use(&vs, &ps);
		States(PLAIN, NO_DEPTH);
		Vk_R_SetSampler(context, 0, 1, &images[0]);
		VkConstants_Set(GFXVK_PS, 2, half, 1);
		Vk_R_SetStreamSource(&s_state->prim, (IDirect3DVertexBuffer9 *)&vb, 0, sizeof(Vertex));
		draw();
	}
	ExpectCost(before, 0, 0, false, "the same draw again");
	before = Now();
	VkConstants_Set(GFXVK_PS, 3, quarter, 1);   // below its last one, but not read
	VkConstants_Set(GFXVK_PS, 100, quarter, 1);
	VkConstants_Set(GFXVK_VS, 0, quarter, 4);
	draw();
	ExpectCost(before, 0, 0, false, "constants no shader reads");
	before = Now();
	for (u32 i = 1; i < 8; i++)
	{
		VkConstants_Set(GFXVK_VS, 9, offsets[i], 1);
		draw();
	}
	ExpectCost(before, 0, 0, true, "a constant for each draw");
	before = Now();
	Vk_R_SetSampler(context, 3, 1, &images[1]);
	draw();
	ExpectCost(before, 0, 0, false, "a texture no shader reads");
	before = Now();
	Vk_R_SetSampler(context, 0, 1, &images[1]);
	Vk_R_SetSampler(context, 0, 1, &images[0]);
	draw();
	ExpectCost(before, 0, 0, false, "a texture taken away and put back");
	before = Now();
	Vk_R_SetSampler(context, 0, 1, &images[1]);
	draw();
	ExpectCost(before, 0, 1, false, "another texture");
	EndFrame();
	for (u32 i = 0; i < 8; i++)
		ExpectCell(i, half, "a constant for each draw");
	Vk_R_DisableSampler(s_state, 0);
	Vk_R_DisableSampler(s_state, 3);
	CHECK(textures[0].references == 1 && textures[1].references == 1, "references left: %d, %d", textures[0].references,
		textures[1].references);
	GfxVkImage_Destroy(&textures[0].image);
	GfxVkImage_Destroy(&textures[1].image);
	GfxVkBuffer_Destroy(&vb.buffer);
	GfxVkBuffer_Destroy(&ib.buffer);
	Vk_R_SetStreamSource(&s_state->prim, nullptr, 0, 0);
	s_state->prim.indexBuffer = nullptr;
	printf("cost: repeated draws, constants, textures\n");
}

// ---- states -------------------------------------------------------------------------------------------------------------
static float ToSrgb(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1 / 2.4f) - 0.055f; }
static float FromSrgb(float v) { return v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f); }

static void TestStates()
{
	const float grey[4] = {0.25f, 0.5f, 0.125f, 0.75f}, clear[4] = {0.5f, 0.25f, 0.25f, 0.25f}, black[4] = {};
	float expected[12][4];
	Clear();
	Use(&s_plainVs, &s_valuePs);
	// 0-1: blending, off again
	States(PLAIN, NO_DEPTH);
	DrawCell(0, grey);
	DrawCell(1, grey);
	States(PLAIN | BLEND_ADD, NO_DEPTH);
	DrawCell(0, clear);
	States(PLAIN, NO_DEPTH);
	DrawCell(1, clear);
	for (u32 k = 0; k < 4; k++)
		expected[0][k] = roundf(grey[k] * 255) / 255 + clear[k];  // what the first draw stored is 8 bits
	memcpy(expected[1], clear, 16);
	// 2-3: the alpha test, at least 128 of 255
	States((PLAIN & ~0x800u) | ALPHA_GE_128, NO_DEPTH);
	DrawCell(2, grey);
	DrawCell(3, clear);
	memcpy(expected[2], grey, 16);
	memcpy(expected[3], black, 16);
	// 4-5: sRGB writes, in the shader and through the target
	States(PLAIN | SRGB, NO_DEPTH);
	DrawCell(4, grey);
	DrawCell(5, grey);
	States(PLAIN | SRGB | BLEND_ADD, NO_DEPTH);
	DrawCell(5, clear);
	for (u32 k = 0; k < 4; k++)
	{
		expected[4][k] = k == 3 ? grey[k] : ToSrgb(grey[k]);
		const float stored = roundf(expected[4][k] * 255) / 255;
		expected[5][k] = k == 3 ? grey[k] + clear[k] : ToSrgb(FromSrgb(stored) + clear[k]);
	}
	// 6: colour written without alpha
	States(PLAIN & ~0x10000000u, NO_DEPTH);
	DrawCell(6, grey);
	memcpy(expected[6], grey, 16);
	expected[6][3] = 0;
	// 7-8: the depth test, and a pass for depth alone (no pixel shader), which mustn't touch colour
	Use(&s_plainVs, nullptr);
	States(PLAIN, 1 | 1 << 2);  // written, D3DCMP_LESS
	DrawCell(7, grey, 0.25f);
	Use(&s_plainVs, &s_valuePs);
	DrawCell(7, clear, 0.5f);   // behind
	DrawCell(8, clear, 0.5f);
	DrawCell(8, grey, 0.25f);   // in front
	memcpy(expected[7], black, 16);
	memcpy(expected[8], grey, 16);
	// 9-10: the depth bias of a state word's offset class, off again with the next word
	s_scale.current.value = 0;
	s_bias.current.value = -1;
	s_biasMult.current.value = 655.36f;  // times 1/65536: a hundredth nearer
	States(PLAIN, 1 | 1 << 2);
	DrawCell(9, clear, 0.5f);
	DrawCell(10, clear, 0.5f);
	States(PLAIN, 1 | 1 << 2 | 0x10);
	DrawCell(9, grey, 0.505f);
	States(PLAIN, 1 | 1 << 2);
	DrawCell(10, grey, 0.505f);
	memcpy(expected[9], grey, 16);
	memcpy(expected[10], clear, 16);
	// 11: the same bias, set directly as the shadow maps do
	DrawCell(11, clear, 0.5f);
	VkState_SetDepthBias(-0.01f, 0);
	DrawCell(11, grey, 0.505f);
	VkState_SetDepthBias(0, 0);
	memcpy(expected[11], grey, 16);
	EndFrame();
	for (u32 n = 0; n < 12; n++)
		ExpectCell(n, expected[n], "states");
	printf("states: 12 cells\n");
}

// ---- textures ------------------------------------------------------------------------------------------------------------
static void TestTextures()
{
	const u32 texels[4] = {0xFF800000, 0xFF008000, 0xFF000080, 0x80808080};  // A8R8G8B8
	const float colors[4][4] = {{128 / 255.0f, 0, 0, 1}, {0, 128 / 255.0f, 0, 1}, {0, 0, 128 / 255.0f, 1},
		{128 / 255.0f, 128 / 255.0f, 128 / 255.0f, 128 / 255.0f}};
	const float opaqueBlack[4] = {0, 0, 0, 1};
	u32 cubeTexels[6];
	for (u32 &t : cubeTexels)
		t = 0xFF404040;
	VkTexture plain = MakeTexture(0x15, 2, 2, VK_IMAGE_USAGE_SAMPLED_BIT), cube = MakeTexture(0x15, 1, 1, VK_IMAGE_USAGE_SAMPLED_BIT, true),
		shadow = MakeTexture(0x4B, 4, 4, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
	Clear();
	Fill(&plain, texels, 16);
	Fill(&cube, cubeTexels, 24);
	VkRecording()->ClearDepthStencil(&shadow.image, true, 0.5f, true, 0);
	const MaterialPixelShader sample = PixelShader("ps_3_0\ndcl_texcoord0 v0\ndcl_2d s2\ntexldp r0, v0, s2\nmov oC0, r0\n");
	const MaterialPixelShader sampleCube = PixelShader("ps_3_0\ndcl_texcoord0 v0\ndcl_cube s2\ntexld r0, v0, s2\nmov oC0, r0\n");
	const MaterialVertexShader fetch = VertexShader("vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_2d s1\ndcl_position o0\n"
		"dcl_texcoord0 o1\nmov o0, v0\ntexldl r0, v1, s1\nmov o1, r0\n");
	GfxImage images[3] = {};
	images[0].texture = (IDirect3DBaseTexture9 *)&plain;
	images[1].texture = (IDirect3DBaseTexture9 *)&cube;
	images[2].texture = (IDirect3DBaseTexture9 *)&shadow;
	const GfxCmdBufContext context = {nullptr, s_state};
	float expected[21][4];
	States(PLAIN, NO_DEPTH);
	Use(&s_plainVs, &sample);
	// 0-3: each texel, point filtered
	Vk_R_SetSampler(context, 2, 1, &images[0]);
	for (u32 i = 0; i < 4; i++)
	{
		const float at[4] = {i & 1 ? 0.75f : 0.25f, i & 2 ? 0.75f : 0.25f, 0, 1};
		DrawCell(i, at);
		memcpy(expected[i], colors[i], 16);
	}
	// 4-5: past the edge, wrapped and then clamped: the state byte's 0x20 is U's
	const float past[4] = {1.25f, 0.25f, 0, 1};
	DrawCell(4, past);
	memcpy(expected[4], colors[0], 16);
	Vk_R_SetSampler(context, 2, 0x21, &images[0]);
	DrawCell(5, past);
	memcpy(expected[5], colors[1], 16);
	// 6: nothing bound, 7: a cube where the shader reads a 2D texture
	Vk_R_DisableSampler(s_state, 2);
	DrawCell(6, past);
	memcpy(expected[6], opaqueBlack, 16);
	Vk_R_SetSampler(context, 2, 1, &images[1]);
	DrawCell(7, past);
	memcpy(expected[7], opaqueBlack, 16);
	// 8: the same cube, as one
	Use(&s_plainVs, &sampleCube);
	DrawCell(8, past);
	expected[8][0] = expected[8][1] = expected[8][2] = 64 / 255.0f;
	expected[8][3] = 1;
	// 9-10: a depth texture compares: 1 where the reference (z / w) is at most what it holds
	Use(&s_plainVs, &sample);
	Vk_R_SetSampler(context, 2, 1, &images[2]);
	for (u32 i = 0; i < 2; i++)
	{
		const float at[4] = {0.5f, 0.5f, i ? 0.75f : 0.25f, 1};
		DrawCell(9 + i, at);
		for (float &v : expected[9 + i])
			v = i ? 0.0f : 1.0f;
	}
	// 11: and the sampler reads colour again after it
	Vk_R_SetSampler(context, 2, 1, &images[0]);
	const float third[4] = {0.25f, 0.75f, 0, 1};
	DrawCell(11, third);
	memcpy(expected[11], colors[2], 16);
	// 12: the vertex shader's
	Vk_R_SetSampler(context, 0x80000001, 1, &images[0]);
	Use(&fetch, &s_valuePs);
	const float second[4] = {0.75f, 0.25f, 0, 0};
	DrawCell(12, second);
	memcpy(expected[12], colors[1], 16);
	// 13-14: two samplers changed at once, read by two shaders one after the other
	const MaterialPixelShader other = PixelShader("ps_3_0\ndcl_texcoord0 v0\ndcl_2d s5\ntexld r0, v0, s5\nmov oC0, r0\n");
	Vk_R_SetSampler(context, 2, 0x21, &images[0]);
	Vk_R_SetSampler(context, 5, 1, &images[0]);
	Use(&s_plainVs, &sample);
	DrawCell(13, past);
	memcpy(expected[13], colors[1], 16);
	Use(&s_plainVs, &other);
	DrawCell(14, past);
	memcpy(expected[14], colors[0], 16);
	// 15-16: another vertex shader, with other bindings, under a pixel shader that stays with its constants
	VkConstants_Set(GFXVK_PS, 0, colors[3], 1);
	Use(&s_plainVs, &s_constantPs);
	DrawCell(15, past);
	Use(&fetch, &s_constantPs);
	DrawCell(16, second);
	memcpy(expected[15], colors[3], 16);
	memcpy(expected[16], colors[3], 16);
	// 17-19: the image's sRGB flag is a sampler's state, which the game changes from draw to draw (1401DB3D0): off, on and
	// off again, the texture and its other states the same
	Use(&s_plainVs, &sample);
	for (u32 n = 17; n < 20; n++)
	{
		images[0].flags = n == 18;
		Vk_R_SetSampler(context, 2, 0x21, &images[0]);
		DrawCell(n, past);
		memcpy(expected[n], colors[1], 16);
		if (n == 18)
			expected[n][1] = FromSrgb(colors[1][1]);
	}
	// 20: the edge of a cube's face, filtered and with wrapping asked for: neither the other side of the face nor the next
	VkTexture halves = MakeTexture(0x15, 2, 2, VK_IMAGE_USAGE_SAMPLED_BIT, true);
	u32 halfTexels[24];
	for (u32 i = 0; i < 24; i++)
		halfTexels[i] = i < 4 ? (i & 1 ? 0xFF000080 : 0xFF800000) : 0xFF008000;
	Fill(&halves, halfTexels, sizeof(halfTexels));
	images[1].texture = (IDirect3DBaseTexture9 *)&halves;
	Use(&s_plainVs, &sampleCube);
	Vk_R_SetSampler(context, 2, 2, &images[1]);
	const float edge[4] = {1, 0.5f, 0.96f, 0};
	DrawCell(20, edge);
	memcpy(expected[20], colors[0], 16);
	EndFrame();
	for (u32 n = 0; n < 21; n++)
		ExpectCell(n, expected[n], "textures");
	CHECK(plain.references == 3 && cube.references == 1 && shadow.references == 1, "references %d %d %d", plain.references,
		cube.references, shadow.references);
	Vk_R_DisableSampler(s_state, 2);
	Vk_R_DisableSampler(s_state, 5);
	Vk_R_DisableSampler(s_state, 17);
	CHECK(plain.references == 1, "references %d", plain.references);
	for (VkTexture *texture : {&plain, &cube, &shadow, &halves})
		GfxVkImage_Destroy(&texture->image);
	printf("textures: 21 cells\n");
}

// ---- vertices ------------------------------------------------------------------------------------------------------------
static void TestStreams()
{
	// Position on stream 0, colour on stream 1, both past the start of their buffers and strided; then the buffers move, as a
	// dynamic one does when it is discarded.
	const D3DVERTEXELEMENT9 elements[] = {{0, 4, 3, 0, 0, 0}, {1, 8, 3, 0, 5, 0}, {0xFF, 0, 17, 0, 0, 0}};
	const GfxVkVertexLayout *two = VkLayout_Create(elements);
	CHECK(two && two != s_layout && VkLayout_Create(elements) == two, "a declaration made twice");
	const u32 strides[2] = {24, 40}, offsets[2] = {48, 80};
	const float colors[2][4] = {{0.5f, 0.25f, 0.75f, 1}, {0.25f, 0.75f, 0.5f, 0.5f}}, zero[4] = {};
	std::vector<u8> bytes[2] = {std::vector<u8>(4096), std::vector<u8>(4096)};
	for (u32 q = 0; q < 8; q++)  // eight cells of four vertices; the second half of each buffer has the other colour
	{
		Vertex v[4];
		Quad((float)(q % 4 * 4), 0, (float)(q % 4 * 4 + 4), 4, 0.5f, zero, zero, v);
		for (u32 i = 0; i < 4; i++)
		{
			memcpy(&bytes[0][q / 4 * 2048 + offsets[0] + (q % 4 * 4 + i) * strides[0] + 4], v[i].position, 16);
			memcpy(&bytes[1][q / 4 * 2048 + offsets[1] + (q % 4 * 4 + i) * strides[1] + 8], colors[(q + q / 4) % 2], 16);
		}
	}
	std::vector<u16> indices(356, 0);  // the draws' start at 7, 13, ...; from 256 on, the third is of the second cell
	for (u32 q = 0; q < 4; q++)
		for (u32 i = 0; i < 6; i++)
			for (u32 half = 0; half < 2; half++)
				indices[half * 256 + 7 + q * 6 + i] = (u16)((half && q == 2 ? 1 : q) * 4 + s_quadIndices[i]);
	VkGeometryBuffer vb[2] = {MakeBuffer(bytes[0].data(), 4096), MakeBuffer(bytes[1].data(), 4096)};
	VkGeometryBuffer ib = MakeBuffer(indices.data(), (u32)indices.size() * 2);
	for (u32 moved = 0; moved < 4; moved++)
	{
		Clear();
		States(PLAIN, NO_DEPTH);
		Use(&s_plainVs, &s_valuePs);
		s_state->prim.vertexDecl = (IDirect3DVertexDeclaration9 *)two;
		for (u32 i = 0; i < 2; i++)
		{
			s_state->prim.streams[i].vb = (IDirect3DVertexBuffer9 *)&vb[i];
			s_state->prim.streams[i].offset = offsets[i];
			s_state->prim.streams[i].stride = strides[i];
		}
		if (moved == 2)  // nothing on stream 1: zeros
			s_state->prim.streams[1] = {};
		s_state->prim.indexBuffer = (IDirect3DIndexBuffer9 *)&ib;
		for (u32 q = 0; q < 4; q++)
		{
			vb[0].currentOffset = vb[1].currentOffset = moved == 1 && q >= 2 ? 2048 : 0;  // within the frame
			ib.currentOffset = moved == 3 && q >= 2 ? 512 : 0;
			const GfxDrawPrimArgs args = {4, 2, (int)(7 + q * 6)};
			if (q != 1)
				Vk_R_DrawIndexedPrimitive(&s_state->prim, &args);
		}
		const GfxDrawPrimArgs none = {4, 0, 0};
		Vk_R_DrawIndexedPrimitive(&s_state->prim, &none);
		EndFrame();
		for (u32 q = 0; q < 4; q++)
			ExpectCell(q, q == (moved == 3 ? 2 : 1) || moved == 2 ? zero : colors[(q + (moved == 1 && q >= 2)) % 2], "streams");
	}
	s_state->prim.vertexDecl = (IDirect3DVertexDeclaration9 *)s_layout;
	Vk_R_SetStreamSource(&s_state->prim, nullptr, 0, 0);
	s_state->prim.indexBuffer = nullptr;
	for (VkGeometryBuffer *buffer : {&vb[0], &vb[1], &ib})
		GfxVkBuffer_Destroy(&buffer->buffer);
	printf("streams: 12 draws\n");
}

// Each primitive type of DrawPrimitiveUP: which pixels are covered.
static void TestPrimitiveTypes()
{
	const float white[4] = {1, 1, 1, 1};
	const auto at = [&](float x, float y) {
		Vertex v = {{ClipX(x), ClipY(y), 0.5f, 1}, {}};
		memcpy(v.value, white, 16);
		return v;
	};
	Clear();
	States(PLAIN, NO_DEPTH);
	Use(&s_plainVs, &s_valuePs);
	bool want[SIZE][SIZE] = {};
	const auto fill = [&](u32 x0, u32 y0, u32 x1, u32 y1) {
		for (u32 y = y0; y < y1; y++)
			for (u32 x = x0; x < x1; x++)
				want[y][x] = true;
	};
	const Vertex list[6] = {at(0, 0), at(8, 0), at(0, 8), at(0, 8), at(8, 0), at(8, 8)};
	VkDraw_Up(&s_state->prim, 4, 2, list, sizeof(Vertex));
	fill(0, 0, 8, 8);
	const Vertex strip[6] = {at(10, 0), at(10, 8), at(14, 0), at(14, 8), at(20, 0), at(20, 8)};
	VkDraw_Up(&s_state->prim, 5, 4, strip, sizeof(Vertex));
	fill(10, 0, 20, 8);
	const Vertex fan[5] = {at(30, 0), at(40, 0), at(40, 8), at(35, 8), at(30, 8)};
	VkDraw_Up(&s_state->prim, 6, 3, fan, sizeof(Vertex));
	fill(30, 0, 40, 8);
	// rows of pixels through their centres; the last pixel of a line isn't drawn
	const Vertex lines[4] = {at(0, 20), at(10, 20), at(20, 20), at(30, 20)};
	VkDraw_Up(&s_state->prim, 2, 2, lines, sizeof(Vertex));
	fill(0, 20, 10, 21);
	fill(20, 20, 30, 21);
	const Vertex lineStrip[3] = {at(0, 25), at(10, 25), at(20, 25)};
	VkDraw_Up(&s_state->prim, 3, 2, lineStrip, sizeof(Vertex));
	fill(0, 25, 20, 26);
	VkDraw_Up(&s_state->prim, 4, 0, list, sizeof(Vertex));  // nothing
	EndFrame();
	for (u32 y = 0; y < SIZE; y++)
		for (u32 x = 0; x < SIZE; x++)
			CHECK((s_pixels[y][x][0] == 255) == want[y][x], "primitive types: pixel (%u, %u) is %s", x, y, want[y][x] ? "missing" : "drawn");
	printf("primitive types: 5\n");
}

// Direct3D 9 has pixel (i, j)'s centre at (i, j) on the screen, and a pixel belongs to the quad whose left and top edges its
// centre is on. So a quad from x0 to x1 covers the pixels x0 <= i < x1, and one laid over a texture texel for texel starts
// half a pixel before the first.
static void TestPixelCenters()
{
	enum { TEXELS = 16 };
	u32 texels[TEXELS * TEXELS];
	for (u32 i = 0; i < TEXELS * TEXELS; i++)
		texels[i] = 0xFF000000 | (i % TEXELS * 16 + 1) << 16 | (i / TEXELS * 16 + 1) << 8;
	VkTexture texture = MakeTexture(0x15, TEXELS, TEXELS, VK_IMAGE_USAGE_SAMPLED_BIT);
	const MaterialPixelShader sample = PixelShader("ps_3_0\ndcl_texcoord0 v0\ndcl_2d s0\ntexld r0, v0, s0\nmov oC0, r0\n");
	GfxImage image = {};
	image.texture = (IDirect3DBaseTexture9 *)&texture;
	const GfxCmdBufContext context = {nullptr, s_state};
	u32 covered = 0;
	for (u32 frame = 0; frame < 12; frame++)
	{
		Clear();
		if (!frame)
			Fill(&texture, texels, sizeof(texels));
		States(PLAIN, NO_DEPTH);
		// four quads apart from each other, at whole, half and other fractions of a pixel
		float quads[4][4];
		const float white[4] = {1, 1, 1, 1};
		Use(&s_plainVs, &s_valuePs);
		for (u32 q = 0; q < 3; q++)
		{
			const float fraction = frame < 4 ? 0 : frame < 8 ? 0.5f : (float)Random(16) / 16;
			const float x = (float)(q % 2 * 32 + Random(12)) + fraction, y = (float)(q / 2 * 32 + Random(12)) + fraction;
			const float r[4] = {x, y, x + 1 + Random(16), y + 1 + Random(16) + (frame >= 8 ? 0.25f : 0)};
			memcpy(quads[q], r, 16);
			DrawQuad(r[0], r[1], r[2], r[3], 0.5f, white, white);
		}
		const u32 tx = 32 + Random(12), ty = 32 + Random(12);
		const float textureQuad[4] = {tx - 0.5f, ty - 0.5f, tx - 0.5f + TEXELS, ty - 0.5f + TEXELS}, corner0[4] = {}, corner1[4] = {1, 1, 0, 0};
		Use(&s_plainVs, &sample);
		Vk_R_SetSampler(context, 0, (u8)(frame & 1 ? 2 : 1), &image);  // linear filtering reads exactly one texel too
		DrawQuad(textureQuad[0], textureQuad[1], textureQuad[2], textureQuad[3], 0.5f, corner0, corner1);
		EndFrame();
		for (u32 y = 0; y < SIZE; y++)
		{
			for (u32 x = 0; x < SIZE; x++)
			{
				u32 want = 0;
				for (u32 q = 0; q < 3; q++)
					if ((float)x >= quads[q][0] && (float)x < quads[q][2] && (float)y >= quads[q][1] && (float)y < quads[q][3])
						want = 0xFFFFFFFF;
				if (x >= tx && x < tx + TEXELS && y >= ty && y < ty + TEXELS)
					want = texels[(y - ty) * TEXELS + x - tx];
				u32 got;
				memcpy(&got, s_pixels[y][x], 4);
				CHECK(got == want, "pixel centres, frame %u: pixel (%u, %u) is %08x, expected %08x", frame, x, y, got, want);
				covered += want != 0;
			}
		}
	}
	Vk_R_DisableSampler(s_state, 0);
	GfxVkImage_Destroy(&texture.image);
	printf("pixel centres: %u pixels covered as expected\n", covered);
}

// ---- code that uses the device itself -----------------------------------------------------------------------------------
static void TestForget()
{
	const float grey[4] = {0.25f, 0.5f, 0.125f, 0.75f}, red[4] = {1, 0, 0, 1}, zero[4] = {};
	Clear();
	States(PLAIN, NO_DEPTH);
	Use(&s_plainVs, &s_constantPs);
	VkConstants_Set(GFXVK_PS, 0, grey, 1);
	DrawCell(0, zero);
	GfxDevice *device = VkRecording();
	device->UploadStageConstants(GFXVK_PS, 0, red, 16);
	device->SetPixelCenters(false);
	GfxVkD3d9RenderState hidden = {};
	hidden.stateBits[0] = 0x4800;  // nothing written
	const GfxVkD3d9States *states = GfxVkD3d9_States(&hidden);
	device->SetRenderStates(states->blend, states->depthStencil, states->rasterizer, 0);
	VkDraw_Forget();
	DrawCell(1, zero);
	EndFrame();
	ExpectCell(0, grey, "before");
	ExpectCell(1, grey, "after VkDraw_Forget");
}

// ---- what can't be done -------------------------------------------------------------------------------------------------
static void Expect(const char *part, const char *what)
{
	CHECK(s_error.find(part) != std::string::npos, "%s: the error is \"%s\"", what, s_error.c_str());
	s_error.clear();
}

static void TestErrors()
{
	const float grey[4] = {0.25f, 0.5f, 0.125f, 0.75f};
	CHECK(s_error.empty(), "an error before: %s", s_error.c_str());
	Clear();
	States(PLAIN, NO_DEPTH);
	const u32 draws = VkRecording()->drawCount;
	const u32 rubbish[3] = {0xFFFF0300, 0x12345678, 0x0000FFFF};
	CHECK(!VkShader_Create(GFXVK_PS, rubbish, 3, "broken_ps"), "rubbish made a shader");
	Expect("broken_ps", "bad bytecode");
	std::string text;
	const std::vector<u32> cut = Sm3_Assemble("ps_3_0\ndcl_texcoord0 v0\nmov oC0, v0\n", &text);
	CHECK(!VkShader_Create(GFXVK_PS, cut.data(), (u32)cut.size() - 1, "cut_ps"), "a program without its end made a shader");
	Expect("cut_ps", "a program cut short");
	CHECK(!VkShader_Create(GFXVK_VS, cut.data(), (u32)cut.size(), "wrong_stage"), "a pixel shader for a vertex shader");
	Expect("wrong_stage", "the wrong stage");
	const D3DVERTEXELEMENT9 bad[] = {{0, 0, 16, 0, 0, 0}, {0xFF, 0, 17, 0, 0, 0}};
	CHECK(!VkLayout_Create(bad), "an unknown element type");
	Expect("vertex declaration", "an unknown element type");

	MaterialVertexShader noVs = {};
	noVs.name = "missing_vs";
	MaterialPixelShader noPs = {};
	noPs.name = "missing_ps";
	Use(&noVs, &s_valuePs);
	DrawCell(0, grey);
	Expect("missing_vs", "a vertex shader never made");
	Use(&s_plainVs, &noPs);
	DrawCell(0, grey);
	Expect("missing_ps", "a pixel shader never made");
	Use(nullptr, &s_valuePs);
	DrawCell(0, grey);
	Expect("without a vertex shader", "no vertex shader");
	Use(&s_plainVs, (const MaterialPixelShader *)0xFFFFFFFFull);
	DrawCell(0, grey);
	Expect("without", "R_InitCmdBufState's unknown pixel shader");
	Use(&s_plainVs, &s_valuePs);
	s_state->prim.vertexDecl = (IDirect3DVertexDeclaration9 *)~0ull;
	DrawCell(0, grey);
	Expect("vertex declaration", "R_InitCmdBufState's unknown declaration");
	s_state->prim.vertexDecl = (IDirect3DVertexDeclaration9 *)s_layout;
	const GfxDrawPrimArgs args = {3, 1, 0};
	Vk_R_DrawIndexedPrimitive(&s_state->prim, &args);
	Expect("index buffer", "no index buffer");
	s_state->renderTargetId = 16;
	DrawCell(0, grey);
	Expect("render target", "no render target");
	s_state->renderTargetId = 1;
	CHECK(VkRecording()->drawCount == draws, "%u of them drew", VkRecording()->drawCount - draws);
	DrawCell(0, grey);
	CHECK(s_error.empty(), "a draw after them: %s", s_error.c_str());
	EndFrame();
	ExpectCell(0, grey, "a draw after errors");
	printf("errors: 11\n");
}

// ---- loading threads -----------------------------------------------------------------------------------------------------
enum { THREADS = 4, PROGRAMS = 40 };
static VkEngineShader *s_made[THREADS][PROGRAMS];
static std::vector<u32> s_programs[PROGRAMS];
static pthread_barrier_t s_together;

static void *Load(void *argument)
{
	const u32 thread = (u32)(size_t)argument;
	for (u32 i = 0; i < PROGRAMS; i++)
	{
		pthread_barrier_wait(&s_together);  // so that all of them find it isn't there yet
		s_made[thread][i] = VkShader_Create(GFXVK_PS, s_programs[i].data(), (u32)s_programs[i].size(), "a thread's shader");
	}
	return nullptr;
}

static void TestThreads()
{
	std::string error;
	for (u32 i = 0; i < PROGRAMS; i++)
		s_programs[i] = Sm3_Assemble("ps_3_0\ndef c1, 0.25, 0." + std::to_string(100 + i) + ", 0, 1\nmov oC0, c1\n", &error);
	pthread_t threads[THREADS];
	pthread_barrier_init(&s_together, nullptr, THREADS);
	for (size_t i = 0; i < THREADS; i++)
		pthread_create(&threads[i], nullptr, Load, (void *)i);
	const float grey[4] = {0.25f, 0.5f, 0.125f, 0.75f};
	Clear();
	States(PLAIN, NO_DEPTH);
	Use(&s_plainVs, &s_valuePs);
	for (u32 n = 0; n < 256; n++)
		DrawCell(n, grey);
	for (pthread_t thread : threads)
		pthread_join(thread, nullptr);
	for (u32 i = 0; i < PROGRAMS; i++)
	{
		CHECK(s_made[0][i] && (!i || s_made[0][i] != s_made[0][i - 1]), "program %u: %p", i, (void *)s_made[0][i]);
		for (u32 t = 1; t < THREADS; t++)
			CHECK(s_made[t][i] == s_made[0][i], "program %u made twice", i);
		MaterialPixelShader ps = {"made by a thread", (IDirect3DPixelShader9 *)s_made[0][i], {}};
		Use(&s_plainVs, &ps);
		DrawCell(i, grey);
	}
	EndFrame();
	for (u32 i = 0; i < PROGRAMS; i++)
	{
		const float want[4] = {0.25f, (100 + i) / 1000.0f, 0, 1};
		ExpectCell(i, want, "a thread's shader");
	}
	printf("threads: %u programs made by %u threads at once\n", PROGRAMS, THREADS);
}

int main()
{
	if (!StartVulkan())
		return 1;
	s_color = MakeTexture(0x15, SIZE, SIZE, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
	s_depth = MakeTexture(0x4B, SIZE, SIZE, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
	gfxRenderTargets[1].color = (IDirect3DSurface9 *)&s_color;
	gfxRenderTargets[1].depthStencil = (IDirect3DSurface9 *)&s_depth;
	CHECK(GfxVkBuffer_Create(&s_readback, SIZE * SIZE * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true), "%s", gfxVk.error);
	s_decodeSamplerFilterState[1] = 0x1101;  // D3DTEXF_POINT both ways, no mip filter, anisotropy 1
	s_decodeSamplerFilterState[2] = 0x2201;  // D3DTEXF_LINEAR
	s_plainVs = VertexShader("vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_position o0\ndcl_texcoord0 o1\nmov o0, v0\nmov o1, v1\n");
	s_valuePs = PixelShader("ps_3_0\ndcl_texcoord0 v0\nmov oC0, v0\n");
	s_constantPs = PixelShader("ps_3_0\nmov oC0, c0\n");
	const D3DVERTEXELEMENT9 elements[] = {{0, 0, 3, 0, 0, 0}, {0, 16, 3, 0, 5, 0}, {0xFF, 0, 17, 0, 0, 0}};
	s_layout = VkLayout_Create(elements);
	Vk_R_InitCmdBufState(s_state);
	s_state->renderTargetId = 1;
	s_state->prim.vertexDecl = (IDirect3DVertexDeclaration9 *)s_layout;
	if (!s_failures)
	{
		TestConstants();
		TestCost();
	TestModels();
		TestStates();
		TestTextures();
		TestStreams();
		TestPrimitiveTypes();
		TestPixelCenters();
		TestForget();
		TestErrors();
		TestThreads();
	}
	CHECK(s_error.empty(), "an error nobody expected: %s", s_error.c_str());
	VkDraw_Shutdown();
	GfxVkPipelines_Shutdown();
	GfxVkImage_Destroy(&s_color.image);
	GfxVkImage_Destroy(&s_depth.image);
	GfxVkBuffer_Destroy(&s_readback);
	return Finish("draws");
}
