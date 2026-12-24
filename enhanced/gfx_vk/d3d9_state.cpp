// The engine's Direct3D 9 state as Vulkan's (d3d9_state.h).

#include <string.h>

#include "d3d9_state.h"
#include "sm3_spirv.h"
#include "vk_platform.h"
#include "gfx_d3d/d3d9_vertex_element.h"

// ---- formats -----------------------------------------------------------------------------------------------
bool GfxVkD3d9_Format(u32 d3dFormat, GfxVkD3d9Format *out)
{
	const VkComponentSwizzle r = VK_COMPONENT_SWIZZLE_R, g = VK_COMPONENT_SWIZZLE_G, one = VK_COMPONENT_SWIZZLE_ONE,
		zero = VK_COMPONENT_SWIZZLE_ZERO;
	memset(out, 0, sizeof(*out));
	out->blockSize = 1;
	out->blockBytes = 4;
	switch (d3dFormat)
	{
	case 0x15:  // D3DFMT_A8R8G8B8
		out->format = VK_FORMAT_B8G8R8A8_UNORM;
		out->srgbFormat = VK_FORMAT_B8G8R8A8_SRGB;
		out->alphaMax = 255;
		return true;
	case 0x16:  // D3DFMT_X8R8G8B8
		out->format = VK_FORMAT_B8G8R8A8_UNORM;
		out->srgbFormat = VK_FORMAT_B8G8R8A8_SRGB;
		out->components.a = one;
		out->noAlpha = true;
		out->alphaMax = 255;
		return true;
	case 0x1C:  // D3DFMT_A8: no colour, so an sRGB read is the same read
		out->format = out->srgbFormat = VK_FORMAT_R8_UNORM;
		out->components = {zero, zero, zero, r};
		out->blockBytes = 1;
		return true;
	// Luminance with sRGB reads has no Vulkan format every GPU samples (and two channels would convert alpha too):
	// such a texture is made A8R8G8B8 when it is loaded.
	case 0x32:  // D3DFMT_L8
		out->format = VK_FORMAT_R8_UNORM;
		out->components = {r, r, r, one};
		out->blockBytes = 1;
		return true;
	case 0x33:  // D3DFMT_A8L8
		out->format = VK_FORMAT_R8G8_UNORM;
		out->components = {r, r, r, g};
		out->blockBytes = 2;
		return true;
	// A channel the format lacks reads as 1 in Direct3D 9, 0 in Vulkan.
	case 0x70:  // D3DFMT_G16R16F
		out->format = VK_FORMAT_R16G16_SFLOAT;
		out->components = {r, g, one, one};
		return true;
	case 0x72:  // D3DFMT_R32F
		out->format = VK_FORMAT_R32_SFLOAT;
		out->components = {r, one, one, one};
		return true;
	case 0x74:  // D3DFMT_A32B32G32R32F
		out->format = VK_FORMAT_R32G32B32A32_SFLOAT;
		out->blockBytes = 16;
		return true;
	case 0x31545844:  // DXT1
		out->format = VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
		out->srgbFormat = VK_FORMAT_BC1_RGBA_SRGB_BLOCK;
		out->blockSize = 4;
		out->blockBytes = 8;
		return true;
	case 0x33545844:  // DXT3
		out->format = VK_FORMAT_BC2_UNORM_BLOCK;
		out->srgbFormat = VK_FORMAT_BC2_SRGB_BLOCK;
		out->blockSize = 4;
		out->blockBytes = 16;
		return true;
	case 0x35545844:  // DXT5
		out->format = VK_FORMAT_BC3_UNORM_BLOCK;
		out->srgbFormat = VK_FORMAT_BC3_SRGB_BLOCK;
		out->blockSize = 4;
		out->blockBytes = 16;
		return true;
	// Not every GPU has the 24-bit ones; the 32-bit float ones hold every value of theirs.
	case 0x4B:  // D3DFMT_D24S8
		out->format = GfxVk_DepthFormatSupported(VK_FORMAT_D24_UNORM_S8_UINT) ? VK_FORMAT_D24_UNORM_S8_UINT
			: VK_FORMAT_D32_SFLOAT_S8_UINT;
		out->depth = true;
		out->depthSteps = 16777216.0f;
		return true;
	case 0x4D:  // D3DFMT_D24X8
		out->format = GfxVk_DepthFormatSupported(VK_FORMAT_X8_D24_UNORM_PACK32) ? VK_FORMAT_X8_D24_UNORM_PACK32
			: VK_FORMAT_D32_SFLOAT;
		out->depth = true;
		out->depthSteps = 16777216.0f;
		return true;
	case 0x50:  // D3DFMT_D16
		out->format = VK_FORMAT_D16_UNORM;
		out->depth = true;
		out->depthSteps = 65536.0f;
		out->blockBytes = 2;
		return true;
	default:
		return false;
	}
}

// ---- render states -----------------------------------------------------------------------------------------
// By the state words' fields, which the original turns into Direct3D's values with s_blendTable (Store 140499570),
// s_blendOpTable, s_cullTable, s_depthTestTable, s_stencilOpTable and s_stencilFuncTable.
static VkBlendFactor BlendFactor(u32 field)
{
	static const u8 factors[16] = {VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE,
		VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR, VK_BLEND_FACTOR_SRC_ALPHA,
		VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,
		VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR};
	return (VkBlendFactor)factors[field & 0xF];
}

static VkBlendOp BlendOp(u32 field)
{
	static const u8 ops[8] = {VK_BLEND_OP_ADD, VK_BLEND_OP_ADD, VK_BLEND_OP_SUBTRACT, VK_BLEND_OP_REVERSE_SUBTRACT,
		VK_BLEND_OP_MIN, VK_BLEND_OP_MAX};
	return (VkBlendOp)ops[field & 7];
}

// With no alpha channel in the target, its alpha is 1.
static VkBlendFactor WithoutTargetAlpha(VkBlendFactor factor)
{
	return factor == VK_BLEND_FACTOR_DST_ALPHA ? VK_BLEND_FACTOR_ONE
		: factor == VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA ? VK_BLEND_FACTOR_ZERO : factor;
}

static VkStencilOpState StencilFace(u32 fields)
{
	// D3DSTENCILOP_KEEP to _DECR and D3DCMP_NEVER to _ALWAYS are Vulkan's in order, but for one pair of ops
	static const u8 ops[8] = {VK_STENCIL_OP_KEEP, VK_STENCIL_OP_ZERO, VK_STENCIL_OP_REPLACE,
		VK_STENCIL_OP_INCREMENT_AND_CLAMP, VK_STENCIL_OP_DECREMENT_AND_CLAMP, VK_STENCIL_OP_INVERT,
		VK_STENCIL_OP_INCREMENT_AND_WRAP, VK_STENCIL_OP_DECREMENT_AND_WRAP};
	VkStencilOpState face = {};
	face.passOp = (VkStencilOp)ops[fields & 7];
	face.failOp = (VkStencilOp)ops[fields >> 3 & 7];
	face.depthFailOp = (VkStencilOp)ops[fields >> 6 & 7];
	face.compareOp = (VkCompareOp)(fields >> 9 & 7);
	face.compareMask = face.writeMask = 0xFF;  // the game leaves Direct3D's defaults, and its reference of 0
	return face;
}

void GfxVkD3d9_ReadStateBits(const u32 activeStateBits[2], u32 refStateBits0, u32 stateBits[2])
{
	stateBits[0] = activeStateBits[0];
	stateBits[1] = activeStateBits[1];
	if (!(refStateBits0 & 0x700))
		stateBits[0] &= ~0x7FF07FFu;  // the blend's
	if (stateBits[0] & 0x800)
		stateBits[0] &= ~0x3000u;     // the alpha test's
	if (stateBits[1] & 2)
		stateBits[1] &= ~0xDu;        // the depth test's, and depth is written only where it is tested
	if (!(stateBits[1] & 0x40))
		stateBits[1] &= 0x3F;         // the stencil's
}

bool GfxVkD3d9_SrgbThroughTarget(u32 stateBits0)
{
	return stateBits0 & 0x40000000 && stateBits0 & 0x700 && stateBits0 & 0x8000000;  // sRGB, blending, colour written
}

void GfxVkD3d9_Describe(const GfxVkD3d9RenderState *state, GfxVkBlendState *blend, GfxVkDepthStencilState *depthStencil,
	GfxVkRasterizerState *rasterizer, GfxVkPixelVariant *variant)
{
	const u32 bits0 = state->stateBits[0], bits1 = state->stateBits[1];

	memset(blend, 0, sizeof(*blend));
	VkPipelineColorBlendAttachmentState *target = &blend->targets[0];
	if (bits0 & 0x8000000)
		target->colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
	if (bits0 & 0x10000000 && !state->targetNoAlpha)
		target->colorWriteMask |= VK_COLOR_COMPONENT_A_BIT;
	if (bits0 & 0x700)
	{
		target->blendEnable = VK_TRUE;
		target->colorBlendOp = BlendOp(bits0 >> 8);
		target->srcColorBlendFactor = BlendFactor(bits0);
		target->dstColorBlendFactor = BlendFactor(bits0 >> 4);
		target->alphaBlendOp = BlendOp(bits0 >> 24);
		target->srcAlphaBlendFactor = BlendFactor(bits0 >> 16);
		target->dstAlphaBlendFactor = BlendFactor(bits0 >> 20);
		if (state->targetNoAlpha)
		{
			target->srcColorBlendFactor = WithoutTargetAlpha(target->srcColorBlendFactor);
			target->dstColorBlendFactor = WithoutTargetAlpha(target->dstColorBlendFactor);
		}
	}
	for (u32 i = 1; i < GFXVK_MAX_COLOR_TARGETS; i++)
		blend->targets[i] = *target;

	// Direct3D 9 tests and writes depth only with D3DRS_ZENABLE on (the field is the test's being off)
	memset(depthStencil, 0, sizeof(*depthStencil));
	static const u8 depthTests[4] = {VK_COMPARE_OP_ALWAYS, VK_COMPARE_OP_LESS, VK_COMPARE_OP_EQUAL,
		VK_COMPARE_OP_LESS_OR_EQUAL};
	if (!(bits1 & 2))
	{
		depthStencil->depthTest = true;
		depthStencil->depthWrite = bits1 & 1;
		depthStencil->depthCompare = (VkCompareOp)depthTests[bits1 >> 2 & 3];
	}
	if (bits1 & 0x40)
	{
		// D3DRS_STENCIL* are the clockwise faces', which are the front here; D3DRS_CCW_STENCIL* the others'
		depthStencil->stencilTest = true;
		depthStencil->front = StencilFace(bits1 >> 8);
		depthStencil->back = StencilFace(bits1 >> 20);
	}

	memset(rasterizer, 0, sizeof(*rasterizer));
	rasterizer->polygonMode = bits0 >> 31 ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL;
	// field 1: D3DCULL_NONE, 2: D3DCULL_CCW, 3: D3DCULL_CW; the front faces are the clockwise ones
	static const u8 culls[4] = {VK_CULL_MODE_NONE, VK_CULL_MODE_NONE, VK_CULL_MODE_BACK_BIT, VK_CULL_MODE_FRONT_BIT};
	rasterizer->cullMode = culls[bits0 >> 14 & 3];
	rasterizer->depthClip = true;
	// Vulkan's constant factor counts the smallest steps a depth takes at the primitive (for a 32-bit float depth, those
	// between 0.5 and 1, where nearly all of a perspective depth range is)
	rasterizer->depthBias = state->depthBias * state->depthSteps;
	rasterizer->slopeScaledDepthBias = state->slopeScaledDepthBias;

	memset(variant, 0, sizeof(*variant));
	variant->alphaFunc = VK_COMPARE_OP_ALWAYS;
	if (!(bits0 & 0x800))
	{
		// field 1: more than 0, 2: less than 128, the others: at least 128
		const u32 test = bits0 >> 12 & 3;
		variant->alphaFunc = test == 1 ? VK_COMPARE_OP_GREATER : test == 2 ? VK_COMPARE_OP_LESS
			: VK_COMPARE_OP_GREATER_OR_EQUAL;
		variant->alphaRef = test == 1 ? 0 : 128;
		variant->alphaMax = state->targetAlphaMax;
	}
	variant->srgbWrite = state->srgbInShader ? bits0 >> 30 & 1 : 0;
}

// Different words often ask for the same Vulkan state, and a pipeline is found by its state objects' ids, so equal
// descriptions share one object.
template <typename T, u32 MAX>
struct StateList
{
	const T *items[MAX];
	u32 count;

	const T *Find(const T *description, const T *(*create)(const T *))
	{
		const size_t skip = sizeof(u32);  // the id
		for (u32 i = 0; i < count; i++)
			if (!memcmp((const u8 *)items[i] + skip, (const u8 *)description + skip, sizeof(T) - skip))
				return items[i];
		if (count == MAX)
		{
			GfxVk_SetError("too many different render states", 0);
			return nullptr;
		}
		const T *made = create(description);
		if (made)
			items[count++] = made;
		return made;
	}
};

enum { STATE_TABLE = 4096, SAMPLER_TABLE = 256 };  // slots, powers of two; filled to at most three quarters

struct StateEntry
{
	bool used;
	GfxVkD3d9RenderState key;
	GfxVkD3d9States states;
};

struct SamplerEntry
{
	u32 decoded;
	float mipBias;
	bool depthCompare;
	VkSampler sampler;             // null: a free slot
};

static StateList<GfxVkBlendState, 2048> s_blends;
static StateList<GfxVkDepthStencilState, 2048> s_depthStencils;
static StateList<GfxVkRasterizerState, 2048> s_rasterizers;
static StateEntry s_states[STATE_TABLE];
static u32 s_stateCount;
static SamplerEntry s_samplers[SAMPLER_TABLE];
static u32 s_samplerCount;

// The pipelines made ahead share the blend states with the draws', which look here only for a combination they haven't had.
static volatile char s_blendLock;

const GfxVkBlendState *GfxVkD3d9_Blend(const GfxVkBlendState *description)
{
	while (__atomic_test_and_set(&s_blendLock, __ATOMIC_ACQUIRE))
		__builtin_ia32_pause();
	const GfxVkBlendState *found = s_blends.Find(description, GfxVkBlendState_Create);
	__atomic_clear(&s_blendLock, __ATOMIC_RELEASE);
	return found;
}

static u32 Hash(const void *data, u32 size)
{
	u32 hash = 2166136261u;
	for (u32 i = 0; i < size; i++)
		hash = (hash ^ ((const u8 *)data)[i]) * 16777619u;
	return hash ^ hash >> 15;
}

const GfxVkD3d9States *GfxVkD3d9_States(const GfxVkD3d9RenderState *state)
{
	static_assert(sizeof(GfxVkD3d9RenderState) == 32, "no padding: compared as bytes");
	u32 slot = Hash(state, sizeof(*state)) & (STATE_TABLE - 1);
	for (; s_states[slot].used; slot = (slot + 1) & (STATE_TABLE - 1))
		if (!memcmp(&s_states[slot].key, state, sizeof(*state)))
			return &s_states[slot].states;
	if (s_stateCount >= STATE_TABLE / 4 * 3)
	{
		GfxVk_SetError("too many render state combinations", 0);
		return nullptr;
	}
	GfxVkBlendState blend;
	GfxVkDepthStencilState depthStencil;
	GfxVkRasterizerState rasterizer;
	StateEntry *entry = &s_states[slot];
	GfxVkD3d9_Describe(state, &blend, &depthStencil, &rasterizer, &entry->states.pixelVariant);
	entry->states.blend = GfxVkD3d9_Blend(&blend);
	entry->states.depthStencil = s_depthStencils.Find(&depthStencil, GfxVkDepthStencilState_Create);
	entry->states.rasterizer = s_rasterizers.Find(&rasterizer, GfxVkRasterizerState_Create);
	if (!entry->states.blend || !entry->states.depthStencil || !entry->states.rasterizer)
		return nullptr;
	entry->key = *state;
	entry->used = true;
	s_stateCount++;
	return &entry->states;
}

// ---- samplers ----------------------------------------------------------------------------------------------
void GfxVkD3d9_DescribeSampler(u32 decoded, float mipBias, bool depthCompare, VkSamplerCreateInfo *out)
{
	const u32 anisotropy = decoded & 0xFF, min = decoded >> 8 & 0xF, mag = decoded >> 12 & 0xF, mip = decoded >> 16 & 0xF;
	const auto address = [](u32 field) {
		// D3DTADDRESS_WRAP, _MIRROR, _CLAMP
		return field == 2 ? VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT : field == 3 ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE
			: VK_SAMPLER_ADDRESS_MODE_REPEAT;
	};
	memset(out, 0, sizeof(*out));
	out->sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
	if (gfxVk.nonSeamlessCubes)
		out->flags = VK_SAMPLER_CREATE_NON_SEAMLESS_CUBE_MAP_BIT_EXT;
	// D3DTEXF_NONE, _POINT, _LINEAR, _ANISOTROPIC
	out->minFilter = min >= 2 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
	out->magFilter = mag >= 2 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
	out->mipmapMode = mip >= 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
	out->addressModeU = address(decoded >> 20 & 3);
	out->addressModeV = address(decoded >> 22 & 3);
	out->addressModeW = address(decoded >> 24 & 3);
	const float maxBias = gfxVk.properties.limits.maxSamplerLodBias;
	out->mipLodBias = mipBias < -maxBias ? -maxBias : mipBias > maxBias ? maxBias : mipBias;
	// No mip filter reads the first level alone. 0.25 rounds down to it and still tells minifying from magnifying.
	out->maxLod = mip ? VK_LOD_CLAMP_NONE : 0.25f;
	if ((min == 3 || mag == 3) && anisotropy > 1 && gfxVk.enabled.samplerAnisotropy)
	{
		const float most = gfxVk.properties.limits.maxSamplerAnisotropy;
		out->anisotropyEnable = VK_TRUE;
		out->maxAnisotropy = (float)anisotropy < most ? (float)anisotropy : most;
	}
	if (depthCompare)
	{
		out->compareEnable = VK_TRUE;
		out->compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
	}
}

VkSampler GfxVkD3d9_Sampler(u32 decoded, float mipBias, bool depthCompare)
{
	decoded &= 0x3FFFFFF;  // without the sRGB bit
	const u32 key[2] = {decoded ^ (depthCompare ? 0x80000000u : 0u), 0};
	u32 slot = Hash(key, 4) & (SAMPLER_TABLE - 1);
	for (; s_samplers[slot].sampler; slot = (slot + 1) & (SAMPLER_TABLE - 1))
	{
		const SamplerEntry *entry = &s_samplers[slot];
		if (entry->decoded == decoded && !memcmp(&entry->mipBias, &mipBias, 4) && entry->depthCompare == depthCompare)
			return entry->sampler;
	}
	if (s_samplerCount >= SAMPLER_TABLE / 4 * 3)
	{
		GfxVk_SetError("too many different samplers", 0);
		return VK_NULL_HANDLE;
	}
	VkSamplerCreateInfo info;
	GfxVkD3d9_DescribeSampler(decoded, mipBias, depthCompare, &info);
	const VkSampler sampler = GfxVkSampler_Create(&info);
	if (sampler)
	{
		s_samplers[slot] = {decoded, mipBias, depthCompare, sampler};
		s_samplerCount++;
	}
	return sampler;
}

// ---- vertices ----------------------------------------------------------------------------------------------
bool GfxVkD3d9_VertexLayout(const D3DVERTEXELEMENT9 *elements, GfxVkVertexLayout *out)
{
	memset(out, 0, sizeof(*out));
	for (; elements->Stream != 0xFF; elements++)
	{
		VkFormat format;
		switch (elements->Type)
		{
		case 1:  // D3DDECLTYPE_FLOAT2
			format = VK_FORMAT_R32G32_SFLOAT;
			break;
		case 2:  // D3DDECLTYPE_FLOAT3
			format = VK_FORMAT_R32G32B32_SFLOAT;
			break;
		case 3:  // D3DDECLTYPE_FLOAT4
			format = VK_FORMAT_R32G32B32A32_SFLOAT;
			break;
		case 4:  // D3DDECLTYPE_D3DCOLOR
			format = VK_FORMAT_B8G8R8A8_UNORM;
			break;
		case 5:  // D3DDECLTYPE_UBYTE4: 0 to 255, as floats
			format = VK_FORMAT_R8G8B8A8_USCALED;
			break;
		default:
			GfxVk_SetError("a vertex element type the renderer doesn't have", elements->Type);
			return false;
		}
		const u8 location = GfxVkSm3_AttributeLocation(elements->Usage, elements->UsageIndex);
		if (location == 0xFF || elements->Stream >= GFXVK_VERTEX_STREAMS || out->attributeCount == GFXVK_VERTEX_ATTRIBUTES)
		{
			GfxVk_SetError("a vertex element the renderer has no place for", elements->Usage << 8 | elements->UsageIndex);
			return false;
		}
		out->attributes[out->attributeCount++] = {location, elements->Stream, format, elements->Offset};
		if (elements->Stream >= out->streamCount)
			out->streamCount = elements->Stream + 1u;
	}
	return true;  // the streams' rates are per vertex, which is 0
}

void GfxVkD3d9_Shutdown()
{
	for (SamplerEntry &entry : s_samplers)
		if (entry.sampler)
			vk.DestroySampler(gfxVk.device, entry.sampler, nullptr);
	memset(s_samplers, 0, sizeof(s_samplers));
	s_samplerCount = 0;
	memset(s_states, 0, sizeof(s_states));
	s_stateCount = 0;
	const auto free = [](auto *list) {
		for (u32 i = 0; i < list->count; i++)
			GfxVkPlatform_Free((void *)list->items[i]);
		memset(list, 0, sizeof(*list));
	};
	free(&s_blends);
	free(&s_depthStencils);
	free(&s_rasterizers);
}
