// Tests of the engine's Direct3D 9 state as Vulkan's (enhanced/gfx_vk/d3d9_state.h, docs/vulkan.md) on a real Vulkan
// implementation. Each state is drawn with, and the pixels are compared with a model of Direct3D 9 written here from its
// documentation: blending, depth, stencil and culling, depth bias, what each texture format reads as, samplers and
// vertex elements. tests/vulkan/run.py builds and runs it under the validation layer.
//
// That the state words mean these Direct3D values to the game is checked against the original (tests/enhanced/
// test_vulkan_state.py).
#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "d3d9_state.h"
#include "gfx_d3d/d3d9_vertex_element.h"
#include "sm3_asm.h"
#include "sm3_spirv.h"

static int s_failures;
static u32 s_checks;

#define CHECK(condition, ...) \
	do \
	{ \
		s_checks++; \
		if (!(condition) && ++s_failures <= 40) \
		{ \
			printf("FAIL "); \
			printf(__VA_ARGS__); \
			printf("\n"); \
		} \
	} while (0)

static u32 s_random = 1;
static u32 Random()
{
	s_random ^= s_random << 13;
	s_random ^= s_random >> 17;
	s_random ^= s_random << 5;
	return s_random;
}
static u32 Random(u32 count) { return Random() % count; }
static float RandomFloat() { return (float)(Random() >> 8) / 16777216.0f; }

enum { SIZE = 64 };
static GfxVkImage s_color;
static GfxVkBuffer s_readback;
static GfxVkShader *s_vs, *s_flat, *s_textured, *s_cube;
static const GfxVkVertexLayout *s_layout;
static GfxDevice s_device;

struct Vertex
{
	float position[4];
	float value[4];                // texcoord0: the colour, or where to read a texture
};

static GfxVkShader *Shader(const char *text)
{
	std::string error;
	const std::vector<u32> tokens = Sm3_Assemble(text, &error);
	GfxVkSm3Options options = {};
	options.precise = true;
	GfxVkSm3Shader converted;
	if (tokens.empty() || !GfxVkSm3_Convert(tokens.data(), (u32)tokens.size(), &options, &converted))
	{
		CHECK(false, "%s: %s%s", text, error.c_str(), tokens.empty() ? "" : converted.error);
		return nullptr;
	}
	GfxVkShader *shader = GfxVkShader_CreateSm3(&converted);
	GfxVkSm3_Free(&converted);
	CHECK(shader, "%s: %s", text, gfxVk.error);
	return shader;
}

static bool Start()
{
	GfxVkInitParms init = {};
	init.validation = true;
	if (!GfxVk_Init(&init))
	{
		printf("FAIL init: %s\n", gfxVk.error);
		return false;
	}
	GfxVkImageParms parms = {};
	parms.width = parms.height = SIZE;
	parms.depth = parms.mipLevels = parms.arrayLayers = 1;
	parms.samples = VK_SAMPLE_COUNT_1_BIT;
	parms.format = VK_FORMAT_R32G32B32A32_SFLOAT;
	parms.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	CHECK(GfxVkImage_Create(&s_color, &parms), "target: %s", gfxVk.error);
	CHECK(GfxVkBuffer_Create(&s_readback, SIZE * SIZE * 16, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true), "%s", gfxVk.error);
	s_vs = Shader("vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_position o0\ndcl_texcoord0 o1\nmov o0, v0\nmov o1, v1\n");
	s_flat = Shader("ps_3_0\ndcl_texcoord0 v0\nmov oC0, v0\n");
	s_textured = Shader("ps_3_0\ndcl_texcoord0 v0\ndcl_2d s0\ntexld r0, v0, s0\nmov oC0, r0\n");
	s_cube = Shader("ps_3_0\ndcl_texcoord0 v0\ndcl_cube s0\ntexld r0, v0, s0\nmov oC0, r0\n");
	const D3DVERTEXELEMENT9 elements[] = {{0, 0, 3, 0, 0, 0}, {0, 16, 3, 0, 5, 0}, {0xFF, 0, 17, 0, 0, 0}};
	GfxVkVertexLayout layout;
	CHECK(GfxVkD3d9_VertexLayout(elements, &layout), "%s", gfxVk.error);
	s_layout = GfxVkVertexLayout_Create(&layout);
	return !s_failures;
}

static void Begin(GfxVkImage *depth, bool clear)
{
	s_device.Begin(GfxVk_BeginFrame());
	const float black[4] = {};
	if (clear)
		s_device.ClearColor(&s_color, black);
	if (depth)
		s_device.ClearDepthStencil(depth, true, 0.5f, depth->aspect & VK_IMAGE_ASPECT_STENCIL_BIT, 0);
	GfxVkImage *targets[1] = {&s_color};
	s_device.SetRenderTargets(1, targets, depth);
	const int full[4] = {0, 0, SIZE, SIZE};
	s_device.SetViewport(full, 0, 1);
	s_device.SetVertexLayout(s_layout);
	s_device.SetShader(GFXVK_VS, s_vs);
	s_device.SetShader(GFXVK_PS, s_flat);
	s_device.SetTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
}

static const float (*End())[4]
{
	s_device.CopyImageToBuffer(&s_color, &s_readback);
	s_device.End();
	CHECK(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);
	vk.DeviceWaitIdle(gfxVk.device);
	return (const float(*)[4])s_readback.allocation.mapped;
}

// The words of a state that draws whatever is there: colour and alpha written, no alpha test, no culling, no depth test.
enum : u32 { WRITE_ALL = 0x18000000, NO_ALPHA_TEST = 0x800, CULL_NONE = 0x4000, NO_DEPTH_TEST = 2, PLAIN = WRITE_ALL | NO_ALPHA_TEST | CULL_NONE };

static GfxVkD3d9RenderState State(u32 bits0, u32 bits1, float depthSteps = 16777216.0f)
{
	GfxVkD3d9RenderState state = {};
	state.stateBits[0] = bits0;
	state.stateBits[1] = bits1;
	state.targetAlphaMax = 255;
	state.depthSteps = depthSteps;
	return state;
}

static void Use(const GfxVkD3d9RenderState &state)
{
	const GfxVkD3d9States *states = GfxVkD3d9_States(&state);
	CHECK(states, "states: %s", gfxVk.error);
	s_device.SetRenderStates(states->blend, states->depthStencil, states->rasterizer, 0);
	s_device.SetPixelVariant(&states->pixelVariant);
}

// A rectangle over the whole target, seen through a scissor of w x h pixels at (x, y). z0 to z1 across the rectangle's
// width in the target; `value` at each corner (left top, right top, left bottom, right bottom), or one for all.
static void Rect(u32 x, u32 y, u32 w, u32 h, float z0, float z1, const float (*value)[4], u32 values, bool clockwise = true)
{
	GfxVkUpload upload;
	if (!GfxVkUpload_Alloc(6 * sizeof(Vertex), 16, &upload))
	{
		CHECK(false, "vertices: %s", gfxVk.error);
		return;
	}
	// clockwise on the screen, whose y goes down where clip space's goes up
	static const u8 corners[2][6] = {{0, 2, 1, 1, 2, 3}, {0, 1, 2, 1, 3, 2}};
	Vertex *v = (Vertex *)upload.data;
	for (u32 i = 0; i < 6; i++)
	{
		const u32 corner = corners[clockwise][i];
		v[i].position[0] = corner & 1 ? 1.0f : -1.0f;
		v[i].position[1] = corner & 2 ? -1.0f : 1.0f;
		v[i].position[2] = corner & 1 ? z1 : z0;
		v[i].position[3] = 1;
		memcpy(v[i].value, value[values == 1 ? 0 : corner], 16);
	}
	const int scissor[4] = {(int)x, (int)y, (int)w, (int)h};
	s_device.SetScissor(scissor);
	s_device.SetVertexBuffer(0, upload.buffer, upload.offset, sizeof(Vertex));
	CHECK(s_device.Draw(6, 1, 0, 0), "draw: %s", gfxVk.error);
}

// ---- blending ----------------------------------------------------------------------------------------------
// D3DBLEND by the state words' field: 1 ZERO, 2 ONE, 3 SRCCOLOR, 4 INVSRCCOLOR, 5 SRCALPHA, 6 INVSRCALPHA, 7 DESTALPHA,
// 8 INVDESTALPHA, 9 DESTCOLOR, 10 INVDESTCOLOR; of the alpha channel, a colour factor is the alpha one.
static float Factor(u32 field, const float *src, const float *dst, u32 channel)
{
	switch (field)
	{
	case 1: return 0;
	case 2: return 1;
	case 3: return src[channel];
	case 4: return 1 - src[channel];
	case 5: return src[3];
	case 6: return 1 - src[3];
	case 7: return dst[3];
	case 8: return 1 - dst[3];
	case 9: return dst[channel];
	default: return 1 - dst[channel];
	}
}

static float Blend(u32 op, u32 srcField, u32 dstField, const float *src, const float *dst, u32 channel)
{
	const float s = src[channel] * Factor(srcField, src, dst, channel), d = dst[channel] * Factor(dstField, src, dst, channel);
	switch (op)
	{
	case 1: return s + d;
	case 2: return s - d;
	case 3: return d - s;
	case 4: return fminf(src[channel], dst[channel]);  // MIN and MAX ignore the factors
	default: return fmaxf(src[channel], dst[channel]);
	}
}

static void TestBlend()
{
	struct Case { u32 bits; bool noAlpha; float src[4], dst[4]; };
	std::vector<Case> cases;
	for (u32 op = 1; op <= 5; op++)
	{
		for (u32 s = 1; s <= 10; s++)
		{
			for (u32 d = 1; d <= 10; d++)
			{
				Case c;
				c.noAlpha = (cases.size() & 3) == 3;
				c.bits = PLAIN | s | d << 4 | op << 8 | (1 + Random(10)) << 16 | (1 + Random(10)) << 20 | (1 + Random(5)) << 24;
				if (!Random(8))
					c.bits &= ~(1u << (27 + Random(2)));  // colour or alpha not written
				for (u32 i = 0; i < 4; i++)
				{
					c.src[i] = RandomFloat();
					c.dst[i] = RandomFloat();
				}
				cases.push_back(c);
			}
		}
	}
	// a target without alpha holds anything there: what it reads as is 1
	Begin(nullptr, true);
	for (size_t i = 0; i < cases.size(); i++)
	{
		const Case &c = cases[i];
		const u32 x = (u32)i % SIZE, y = (u32)i / SIZE;
		Use(State(PLAIN, NO_DEPTH_TEST));
		Rect(x, y, 1, 1, 0.5f, 0.5f, &c.dst, 1);
		GfxVkD3d9RenderState state = State(c.bits, NO_DEPTH_TEST);
		state.targetNoAlpha = c.noAlpha;
		Use(state);
		Rect(x, y, 1, 1, 0.5f, 0.5f, &c.src, 1);
	}
	const float(*pixels)[4] = End();
	for (size_t i = 0; i < cases.size(); i++)
	{
		const Case &c = cases[i];
		float dst[4];
		memcpy(dst, c.dst, 16);
		if (c.noAlpha)
			dst[3] = 1;
		for (u32 k = 0; k < 4; k++)
		{
			const bool alpha = k == 3, written = c.bits >> (alpha ? 28 : 27) & 1;
			if (alpha && c.noAlpha)
				continue;
			const u32 fields = alpha ? c.bits >> 16 : c.bits;
			const float expected = !written ? c.dst[k] : Blend(fields >> 8 & 7, fields & 0xF, fields >> 4 & 0xF, c.src, dst, k);
			CHECK(fabsf(pixels[i][k] - expected) < 1e-5f, "blend %08x%s: %c is %g, expected %g", c.bits,
				c.noAlpha ? " (no target alpha)" : "", "rgba"[k], pixels[i][k], expected);
		}
	}
	printf("blend: %zu state words\n", cases.size());
}

// D3DRS_SRGBWRITEENABLE on an 8-bit target: what is stored is the sRGB form, and a blend works on the colours, not on
// their sRGB forms. Draws of every kind follow each other, so the target changes form in between.
static float FromSrgb(float v) { return v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f); }
static float ToSrgb(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * powf(v, 1 / 2.4f) - 0.055f; }

static void TestSrgbWrites()
{
	enum { CASES = 400 };
	struct Case { u32 bits; float src[4], dst[4]; };
	std::vector<Case> cases(CASES);
	GfxVkD3d9Format format;
	GfxVkD3d9_Format(0x15, &format);
	GfxVkImage target;
	GfxVkImageParms parms = {};
	parms.width = parms.height = SIZE;
	parms.depth = parms.mipLevels = parms.arrayLayers = 1;
	parms.samples = VK_SAMPLE_COUNT_1_BIT;
	parms.format = format.format;
	parms.srgbTargetFormat = format.srgbFormat;
	parms.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	CHECK(GfxVkImage_Create(&target, &parms), "target: %s", gfxVk.error);
	Begin(nullptr, true);
	GfxVkImage *targets[1] = {&target};
	const float black[4] = {};
	s_device.ClearColor(&target, black);
	s_device.SetRenderTargets(1, targets, nullptr);
	for (u32 i = 0; i < CASES; i++)
	{
		Case &c = cases[i];
		const bool blend = Random(3) != 0;
		c.bits = PLAIN | (Random(3) ? 0x40000000u : 0u);
		if (blend)
			c.bits |= 5 | 6 << 4 | 1 << 8 | 2 << 16 | 1 << 20 | 1 << 24;  // colour by the source's alpha; alpha stored
		for (u32 k = 0; k < 4; k++)
		{
			c.src[k] = RandomFloat();
			c.dst[k] = (float)Random(256) / 255;
		}
		const u32 x = i % SIZE, y = i / SIZE;
		s_device.SetSrgbWrite(false);
		Use(State(PLAIN, NO_DEPTH_TEST));
		Rect(x, y, 1, 1, 0.5f, 0.5f, &c.dst, 1);
		GfxVkD3d9RenderState state = State(c.bits, NO_DEPTH_TEST);
		const bool through = GfxVkD3d9_SrgbThroughTarget(c.bits);
		CHECK(through == (blend && c.bits & 0x40000000), "sRGB through the target: %d for %08x", through, c.bits);
		s_device.SetSrgbWrite(through);
		state.srgbInShader = !through;
		Use(state);
		Rect(x, y, 1, 1, 0.5f, 0.5f, &c.src, 1);
	}
	s_device.CopyImageToBuffer(&target, &s_readback);
	s_device.End();
	CHECK(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);
	vk.DeviceWaitIdle(gfxVk.device);
	const u8 *pixels = (const u8 *)s_readback.allocation.mapped;
	for (u32 i = 0; i < CASES; i++)
	{
		const Case &c = cases[i];
		const bool srgb = c.bits & 0x40000000, blend = c.bits & 0x700;
		for (u32 k = 0; k < 4; k++)
		{
			float value = c.src[k];
			if (blend && k < 3)
				value = c.src[k] * c.src[3] + (srgb ? FromSrgb(c.dst[k]) : c.dst[k]) * (1 - c.src[3]);
			const float expected = (srgb && k < 3 ? ToSrgb(value) : value) * 255, got = pixels[i * 4 + (k < 3 ? 2 - k : 3)];
			// half a step of rounding; as much again for the driver's sRGB curve; a blend may be worked out in 8 bits, where
			// the two factors and the two products are each rounded
			CHECK(fabsf(got - expected) <= (k == 3 ? 0.51f : blend ? 1.6f : srgb ? 1.1f : 0.51f), "sRGB write, state %08x: %c is %g, expected %g", c.bits,
				"rgba"[k], got, expected);
		}
	}
	GfxVkImage_Destroy(&target);
	printf("sRGB writes: %u draws\n", (u32)CASES);
}

// ---- depth, stencil and culling ----------------------------------------------------------------------------
static bool Compare(u32 d3dcmp, float a, float b)
{
	switch (d3dcmp)
	{
	case 1: return false;
	case 2: return a < b;
	case 3: return a == b;
	case 4: return a <= b;
	case 5: return a > b;
	case 6: return a != b;
	case 7: return a >= b;
	default: return true;
	}
}

static u32 StencilOp(u32 field, u32 value)
{
	switch (field)
	{
	case 0: return value;                          // D3DSTENCILOP_KEEP
	case 1: case 2: return 0;                      // ZERO; REPLACE, with the game's reference
	case 3: return value == 255 ? 255 : value + 1; // INCRSAT
	case 4: return value ? value - 1 : 0;          // DECRSAT
	case 5: return ~value & 0xFF;                  // INVERT
	case 6: return (value + 1) & 0xFF;             // INCR
	default: return (value - 1) & 0xFF;            // DECR
	}
}

static void Raw(const GfxVkBlendState *blend, const GfxVkDepthStencilState *depth, u8 reference)
{
	GfxVkRasterizerState raster = {};
	raster.depthClip = true;
	static const GfxVkRasterizerState *plain = GfxVkRasterizerState_Create(&raster);
	const GfxVkPixelVariant variant = {VK_COMPARE_OP_ALWAYS, 0, 0, 0, 0};
	s_device.SetRenderStates(blend, depth, plain, reference);
	s_device.SetPixelVariant(&variant);
}

static void CreateDepth(u32 d3dFormat, GfxVkImage *image, GfxVkD3d9Format *format)
{
	CHECK(GfxVkD3d9_Format(d3dFormat, format), "format %#x", d3dFormat);
	GfxVkImageParms parms = {};
	parms.width = parms.height = SIZE;
	parms.depth = parms.mipLevels = parms.arrayLayers = 1;
	parms.samples = VK_SAMPLE_COUNT_1_BIT;
	parms.format = format->format;
	parms.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	CHECK(GfxVkImage_Create(image, &parms), "depth %#x: %s", d3dFormat, gfxVk.error);
}

static void TestDepthStencil()
{
	struct Case { u32 bits0, bits1; float z; bool clockwise; u32 stencil; };
	enum { CASES = 1024 };
	std::vector<Case> cases(CASES);
	for (Case &c : cases)
	{
		c.bits0 = (WRITE_ALL | NO_ALPHA_TEST) | (1 + Random(3)) << 14;
		c.bits1 = Random(2) | (Random(4) ? 0 : NO_DEPTH_TEST) | Random(4) << 2;
		if (Random(4))
			c.bits1 |= 0xC0 | (Random() & 0xFFFFFF00);  // both faces' fields, as R_ChangeState_1 leaves them
		c.z = 0.25f * (float)(1 + Random(3));
		c.clockwise = Random(2);
		c.stencil = Random(3) ? Random(256) : Random(2) * 255;
	}
	GfxVkImage depth;
	GfxVkD3d9Format format;
	CreateDepth(0x4B, &depth, &format);  // D24S8
	GfxVkBlendState off = {}, on = {};
	on.targets[0].colorWriteMask = 0xF;
	const GfxVkBlendState *noColor = GfxVkBlendState_Create(&off), *color = GfxVkBlendState_Create(&on);
	GfxVkDepthStencilState desc = {};
	desc.stencilTest = true;
	desc.front = {VK_STENCIL_OP_REPLACE, VK_STENCIL_OP_REPLACE, VK_STENCIL_OP_REPLACE, VK_COMPARE_OP_ALWAYS, 0xFF, 0xFF, 0};
	desc.back = desc.front;
	const GfxVkDepthStencilState *setStencil = GfxVkDepthStencilState_Create(&desc);
	desc.front = desc.back = {VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_STENCIL_OP_KEEP, VK_COMPARE_OP_EQUAL, 0xFF, 0xFF, 0};
	desc.depthTest = true;
	desc.depthCompare = VK_COMPARE_OP_EQUAL;
	const GfxVkDepthStencilState *bothEqual = GfxVkDepthStencilState_Create(&desc);
	const float red[4] = {1, 0, 0, 0}, green[4] = {0, 1, 0, 0};
	GfxVkBlendState add = on;
	add.targets[0].blendEnable = VK_TRUE;
	add.targets[0].srcColorBlendFactor = add.targets[0].dstColorBlendFactor = VK_BLEND_FACTOR_ONE;
	const GfxVkBlendState *adding = GfxVkBlendState_Create(&add);

	std::vector<bool> drawn(CASES);
	Begin(&depth, true);
	for (u32 i = 0; i < CASES; i++)
	{
		const Case &c = cases[i];
		const u32 x = i % SIZE, y = i / SIZE;
		Raw(noColor, setStencil, (u8)c.stencil);
		Rect(x, y, 1, 1, 0, 0, &red, 1);
		Use(State(c.bits0, c.bits1, format.depthSteps));
		Rect(x, y, 1, 1, c.z, c.z, &red, 1, c.clockwise);

		// Direct3D 9: a face, its stencil, then depth (cleared to 0.5)
		const u32 cull = c.bits0 >> 14 & 3;  // 1 none, 2 the counterclockwise, 3 the clockwise
		float z = 0.5f;
		u32 stencil = c.stencil;
		bool passes = false;
		if (cull == 1 || (cull == 2) == c.clockwise)
		{
			const bool testStencil = c.bits1 & 0x40, testDepth = !(c.bits1 & NO_DEPTH_TEST);
			const u32 face = c.clockwise ? c.bits1 >> 8 : c.bits1 >> 20;
			static const u32 depthFunctions[4] = {8, 2, 3, 4};
			const bool stencilPasses = !testStencil || Compare((face >> 9 & 7) + 1, 0, (float)stencil);
			const bool depthPasses = !testDepth || Compare(depthFunctions[c.bits1 >> 2 & 3], c.z, 0.5f);
			if (testStencil)
				stencil = StencilOp(!stencilPasses ? face >> 3 & 7 : !depthPasses ? face >> 6 & 7 : face & 7, stencil);
			passes = stencilPasses && depthPasses;
			if (passes && testDepth && c.bits1 & 1)
				z = c.z;
		}
		drawn[i] = passes;
		// green where both hold exactly what they should now
		Raw(adding, bothEqual, (u8)stencil);
		Rect(x, y, 1, 1, z, z, &green, 1);
	}
	(void)color;
	const float(*pixels)[4] = End();
	for (u32 i = 0; i < CASES; i++)
	{
		const Case &c = cases[i];
		CHECK((pixels[i][0] == 1) == drawn[i], "states %08x %08x, %s at depth %g: %s", c.bits0, c.bits1,
			c.clockwise ? "clockwise" : "counterclockwise", c.z, drawn[i] ? "not drawn" : "drawn");
		CHECK(pixels[i][1] == 1, "states %08x %08x, %s at depth %g, stencil %u: wrong depth or stencil after", c.bits0,
			c.bits1, c.clockwise ? "clockwise" : "counterclockwise", c.z, c.stencil);
	}
	GfxVkImage_Destroy(&depth);
	printf("depth, stencil and culling: %u state words\n", (u32)CASES);
}

// D3DRS_DEPTHBIAS moves a depth by that much, D3DRS_SLOPESCALEDEPTHBIAS by its slope per pixel times that.
static void TestDepthBias()
{
	static const u32 formats[] = {0x4B, 0x4D, 0x50};
	static const float biases[] = {0, 1e-3f, -1e-3f, -0.02f, 1.0f / 1024}, slopes[] = {0, 2, -1.5f};
	GfxVkBlendState on = {};
	on.targets[0].colorWriteMask = 0xF;
	const GfxVkBlendState *color = GfxVkBlendState_Create(&on);
	GfxVkDepthStencilState desc = {};
	desc.depthTest = true;
	desc.depthCompare = VK_COMPARE_OP_LESS;
	const GfxVkDepthStencilState *less = GfxVkDepthStencilState_Create(&desc);
	const float white[4] = {1, 1, 1, 1};
	u32 count = 0;
	for (const u32 d3dFormat : formats)
	{
		GfxVkImage depth;
		GfxVkD3d9Format format;
		CreateDepth(d3dFormat, &depth, &format);
		Begin(&depth, true);
		const float z0 = 0.6f, z1 = 0.9f, perPixel = (z1 - z0) / SIZE, step = 2.5f / format.depthSteps + 2e-6f;
		u32 i = 0;
		for (const float bias : biases)
		{
			for (const float slope : slopes)
			{
				GfxVkD3d9RenderState state = State(PLAIN, 1, format.depthSteps);  // writes depth, always passes
				state.depthBias = bias;
				state.slopeScaledDepthBias = slope;
				Use(state);
				Rect(0, i, SIZE, 1, z0, z1, &white, 1);
				const float expected = bias + slope * perPixel;
				// one step nearer passes, one step further doesn't
				Raw(color, less, 0);
				const float near[4] = {1, 0, 0, 0}, far[4] = {0, 1, 0, 0};
				Rect(0, i, SIZE / 2, 1, z0 + expected - step, z1 + expected - step, &near, 1);
				Rect(SIZE / 2, i, SIZE / 2, 1, z0 + expected + step, z1 + expected + step, &far, 1);
				i++;
			}
		}
		const float(*pixels)[4] = End();
		i = 0;
		for (const float bias : biases)
		{
			for (const float slope : slopes)
			{
				const float *left = pixels[i * SIZE + 20], *right = pixels[i * SIZE + 50];
				CHECK(left[0] == 1 && left[1] == 0 && right[0] == 1 && right[1] == 1,
					"format %#x, bias %g, slope %g: the depth is %s than expected", d3dFormat, bias, slope,
					left[1] == 1 ? "nearer" : "further");
				i++;
				count++;
			}
		}
		GfxVkImage_Destroy(&depth);
	}
	printf("depth bias: %u cases\n", count);
}

// ---- texture formats ---------------------------------------------------------------------------------------
static void Color565(u32 c, float *out)
{
	out[0] = (float)(c >> 11 & 31) / 31;
	out[1] = (float)(c >> 5 & 63) / 63;
	out[2] = (float)(c & 31) / 31;
}

// What Direct3D 9 reads from a texel: the missing channels are 1, but colour is 0 for A8.
static void Texel(u32 format, const u8 *data, u32 x, u32 y, float *out)
{
	const u32 i = y * 4 + x;
	out[0] = out[1] = out[2] = out[3] = 1;
	switch (format)
	{
	case 0x15: case 0x16:
		for (u32 k = 0; k < 3; k++)
			out[k] = data[i * 4 + 2 - k] / 255.0f;
		if (format == 0x15)
			out[3] = data[i * 4 + 3] / 255.0f;
		break;
	case 0x1C:
		out[0] = out[1] = out[2] = 0;
		out[3] = data[i] / 255.0f;
		break;
	case 0x32:
		out[0] = out[1] = out[2] = data[i] / 255.0f;
		break;
	case 0x33:
		out[0] = out[1] = out[2] = data[i * 2] / 255.0f;
		out[3] = data[i * 2 + 1] / 255.0f;
		break;
	case 0x70:
		for (u32 k = 0; k < 2; k++)
		{
			u16 half;
			memcpy(&half, data + i * 4 + k * 2, 2);
			out[k] = ldexpf((float)(1024 + (half & 1023)), (half >> 10 & 31) - 25) * (half >> 15 ? -1.0f : 1.0f);
		}
		break;
	case 0x72:
		memcpy(out, data + i * 4, 4);
		break;
	case 0x74:
		memcpy(out, data + i * 16, 16);
		break;
	default:  // DXT: an alpha block for DXT3 and DXT5, then the colour block
	{
		const bool dxt1 = format == 0x31545844;
		const u8 *color = data + (dxt1 ? 0 : 8);
		const u32 c0 = color[0] | color[1] << 8, c1 = color[2] | color[3] << 8, code = color[4 + y] >> (2 * x) & 3;
		float a[3], b[3];
		Color565(c0, a);
		Color565(c1, b);
		const bool threeColors = dxt1 && c0 <= c1;
		for (u32 k = 0; k < 3; k++)
			out[k] = code == 0 ? a[k] : code == 1 ? b[k] : threeColors ? (code == 2 ? (a[k] + b[k]) / 2 : 0)
				: code == 2 ? (2 * a[k] + b[k]) / 3 : (a[k] + 2 * b[k]) / 3;
		if (threeColors && code == 3)
			out[3] = 0;
		if (format == 0x33545844)
			out[3] = (float)(data[y * 2 + x / 2] >> (x & 1 ? 4 : 0) & 15) / 15;
		if (format == 0x35545844)
		{
			unsigned long long bits = 0;
			for (u32 k = 0; k < 6; k++)
				bits |= (unsigned long long)data[2 + k] << (8 * k);
			const u32 c = (u32)(bits >> (3 * i)) & 7;
			const float a0 = data[0], a1 = data[1];
			out[3] = (c == 0 ? a0 : c == 1 ? a1 : a0 > a1 ? ((8 - (float)c) * a0 + ((float)c - 1) * a1) / 7
				: c == 6 ? 0 : c == 7 ? 255 : ((6 - (float)c) * a0 + ((float)c - 1) * a1) / 5) / 255;
		}
	}
	}
}

static void CreateTexture(GfxVkImage *image, const GfxVkD3d9Format *format, bool srgb, u32 size, u32 levels)
{
	GfxVkImageParms parms = {};
	parms.width = parms.height = size;
	parms.depth = parms.arrayLayers = 1;
	parms.mipLevels = levels;
	parms.samples = VK_SAMPLE_COUNT_1_BIT;
	parms.format = format->format;
	parms.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	parms.components = format->components;
	parms.textureFormat = srgb ? format->srgbFormat : VK_FORMAT_UNDEFINED;
	CHECK(GfxVkImage_Create(image, &parms), "texture: %s", gfxVk.error);
}

static void Upload(VkCommandBuffer cmd, GfxVkImage *image, u32 level, const void *data, u32 bytes, u32 layer = 0)
{
	GfxVkUpload upload;
	CHECK(GfxVkUpload_Alloc(bytes, 16, &upload), "texels: %s", gfxVk.error);
	memcpy(upload.data, data, bytes);
	GfxVkImage_Transition(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	VkBufferImageCopy region = {};
	region.bufferOffset = upload.offset;
	region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, level, layer, 1};
	region.imageExtent = {image->extent.width >> level, image->extent.height >> level, 1};
	vk.CmdCopyBufferToImage(cmd, upload.buffer, image->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
}

// A decoded sampler word: anisotropy, minifying, magnifying and mip filters, then the three address modes.
static u32 SamplerWord(u32 min, u32 mag, u32 mip, u32 address, u32 anisotropy = 1)
{
	return anisotropy | min << 8 | mag << 12 | mip << 16 | address << 20 | address << 22 | address << 24;
}
enum { NONE, POINT, LINEAR, ANISOTROPIC };  // D3DTEXTUREFILTERTYPE
enum { WRAP = 1, MIRROR, CLAMP };           // D3DTEXTUREADDRESS

static void TestFormats()
{
	static const u32 formats[] = {0x15, 0x16, 0x1C, 0x32, 0x33, 0x70, 0x72, 0x74, 0x31545844, 0x33545844, 0x35545844};
	enum { TRIES = 12 };
	const float corners[4][4] = {{0, 0, 0, 0}, {1, 0, 0, 0}, {0, 1, 0, 0}, {1, 1, 0, 0}};
	u32 count = 0;
	for (const u32 d3dFormat : formats)
	{
		for (u32 srgb = 0; srgb < 2; srgb++)
		{
			GfxVkD3d9Format format;
			CHECK(GfxVkD3d9_Format(d3dFormat, &format), "format %#x", d3dFormat);
			if (srgb && !format.srgbFormat)
				continue;
			GfxVkImage images[TRIES];
			u8 data[TRIES][256];
			const u32 bytes = format.blockSize == 4 ? format.blockBytes : 16 * format.blockBytes;
			const VkCommandBuffer cmd = GfxVk_BeginFrame();
			for (u32 n = 0; n < TRIES; n++)
			{
				for (u8 &b : data[n])
					b = (u8)Random();
				if (d3dFormat == 0x70)  // finite, normal halves
					for (u32 i = 1; i < 64; i += 2)
						data[n][i] = (u8)((data[n][i] & 0xB8) + 0x08);
				if (d3dFormat == 0x72 || d3dFormat == 0x74)
					for (u32 i = 0; i < 64; i++)
					{
						const float value = RandomFloat() * 200 - 100;
						memcpy(data[n] + i * 4, &value, 4);
					}
				CreateTexture(&images[n], &format, srgb, 4, 1);
				Upload(cmd, &images[n], 0, data[n], bytes);
			}
			CHECK(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);
			Begin(nullptr, true);
			Use(State(PLAIN, NO_DEPTH_TEST));
			s_device.SetShader(GFXVK_PS, s_textured);
			s_device.SetSampler(GFXVK_PS, 0, GfxVkD3d9_Sampler(SamplerWord(POINT, POINT, NONE, CLAMP), 0, false));
			for (u32 n = 0; n < TRIES; n++)
			{
				const int rect[4] = {(int)(n % 8) * 4, (int)(n / 8) * 4, 4, 4};
				s_device.SetViewport(rect, 0, 1);
				s_device.SetTexture(GFXVK_PS, 0, &images[n], images[n].textureView);
				Rect((u32)rect[0], (u32)rect[1], 4, 4, 0.5f, 0.5f, corners, 4);
			}
			const float(*pixels)[4] = End();
			// a GPU's decoder rounds a block's ends and what it mixes from them its own way
			const float allowed = format.blockSize == 4 ? 2.0f / 255 : 1e-6f;
			for (u32 n = 0; n < TRIES; n++)
			{
				for (u32 i = 0; i < 16; i++)
				{
					const float *got = pixels[(n / 8 * 4 + i / 4) * SIZE + n % 8 * 4 + i % 4];
					float expected[4];
					Texel(d3dFormat, data[n], i % 4, i / 4, expected);
					for (u32 k = 0; k < 4; k++)
					{
						// the conversion from sRGB may be off by half a step of the 8 bits it converts (Direct3D's rule)
						const bool converted = srgb && k < 3;
						const float value = converted ? ToSrgb(got[k]) : got[k], want = expected[k];
						CHECK(fabsf(value - want) <= (converted ? allowed + 0.5f / 255 : allowed) * fmaxf(1, fabsf(want)),
							"format %#x%s, texel %u: %c is %g, expected %g", d3dFormat, srgb ? " sRGB" : "", i, "rgba"[k], value, want);
					}
				}
				GfxVkImage_Destroy(&images[n]);
			}
			count++;
		}
	}
	GfxVkD3d9Format unknown;
	CHECK(!GfxVkD3d9_Format(0x17, &unknown), "R5G6B5 has a format");
	printf("texture formats: %u, sRGB reads included\n", count);
}

// ---- samplers ----------------------------------------------------------------------------------------------
static int Address(u32 mode, int texel, int size)
{
	if (mode == CLAMP)
		return texel < 0 ? 0 : texel >= size ? size - 1 : texel;
	const int turn = (int)floorf((float)texel / (float)size), within = texel - turn * size;
	return mode == MIRROR && turn & 1 ? size - 1 - within : within;
}

static void TestSamplers()
{
	enum { TEXELS = 8, LEVELS = 4 };
	GfxVkD3d9Format format;
	GfxVkD3d9_Format(0x74, &format);
	GfxVkImage image;
	CreateTexture(&image, &format, false, TEXELS, LEVELS);
	float level0[TEXELS * TEXELS][4], constant[TEXELS * TEXELS][4];
	for (auto &texel : level0)
		for (float &value : texel)
			value = RandomFloat();
	const VkCommandBuffer cmd = GfxVk_BeginFrame();
	Upload(cmd, &image, 0, level0, sizeof(level0));
	for (u32 level = 1; level < LEVELS; level++)
	{
		for (auto &texel : constant)
			for (float &value : texel)
				value = (float)level * 10;  // which level a read came from
		Upload(cmd, &image, level, constant, sizeof(constant) >> (2 * level));
	}
	CHECK(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);

	// the first level through each address mode and filter, 8 pixels a texel over [-1.5, 2.5) of the texture in u and v
	u32 count = 0;
	for (u32 mode = WRAP; mode <= CLAMP; mode++)
	{
		for (u32 filter = POINT; filter <= LINEAR; filter++)
		{
			const float corners[4][4] = {{-1.5f, -1.5f, 0, 0}, {2.5f, -1.5f, 0, 0}, {-1.5f, 2.5f, 0, 0}, {2.5f, 2.5f, 0, 0}};
			Begin(nullptr, true);
			Use(State(PLAIN, NO_DEPTH_TEST));
			s_device.SetShader(GFXVK_PS, s_textured);
			s_device.SetTexture(GFXVK_PS, 0, &image, image.textureView);
			s_device.SetSampler(GFXVK_PS, 0, GfxVkD3d9_Sampler(SamplerWord(filter, filter, NONE, mode), 0, false));
			Rect(0, 0, SIZE, SIZE, 0.5f, 0.5f, corners, 4);
			const float(*pixels)[4] = End();
			for (u32 y = 0; y < SIZE; y++)
			{
				for (u32 x = 0; x < SIZE; x++)
				{
					const float u = (((float)x + 0.5f) / SIZE * 4 - 1.5f) * TEXELS, v = (((float)y + 0.5f) / SIZE * 4 - 1.5f) * TEXELS;
					const float s = filter == POINT ? u : u - 0.5f, t = filter == POINT ? v : v - 0.5f;
					const int s0 = (int)floorf(s), t0 = (int)floorf(t);
					const float fs = filter == POINT ? 0 : s - (float)s0, ft = filter == POINT ? 0 : t - (float)t0;
					float expected = 0;
					for (int k = 0; k < 4; k++)
						expected += (k & 1 ? fs : 1 - fs) * (k & 2 ? ft : 1 - ft)
							* level0[Address(mode, t0 + (k >> 1), TEXELS) * TEXELS + Address(mode, s0 + (k & 1), TEXELS)][0];
					// a GPU's filter weights have 8 bits
					CHECK(fabsf(pixels[y * SIZE + x][0] - expected) < 1.0f / 128, "address mode %u, filter %u, pixel (%u, %u): %g, expected %g",
						mode, filter, x, y, pixels[y * SIZE + x][0], expected);
				}
			}
			count++;
		}
	}

	// the mip filters, by a texture shrunk by 2^lod; levels 1 to 3 hold 10 times their number
	struct Mip { u32 filter; float lod, bias, low, high; };
	static const Mip mips[] = {{NONE, 2, 0, 0, 1}, {NONE, 0, 2, 0, 1}, {POINT, 1, 0, 10, 10}, {POINT, 2, 0, 20, 20}, {POINT, 1, 1, 20, 20},
		{POINT, 2, -1, 10, 10}, {LINEAR, 1.5f, 0, 14.9f, 15.1f}, {LINEAR, 1, 1.25f, 22.4f, 22.6f}, {LINEAR, 2, 5, 30, 30}};
	for (u32 aniso = 0; aniso < 2; aniso++)
	{
		for (const Mip &m : mips)
		{
			const float extent = powf(2, m.lod) * SIZE / TEXELS;
			const float corners[4][4] = {{0, 0, 0, 0}, {extent, 0, 0, 0}, {0, extent, 0, 0}, {extent, extent, 0, 0}};
			Begin(nullptr, true);
			Use(State(PLAIN, NO_DEPTH_TEST));
			s_device.SetShader(GFXVK_PS, s_textured);
			s_device.SetTexture(GFXVK_PS, 0, &image, image.textureView);
			s_device.SetSampler(GFXVK_PS, 0, GfxVkD3d9_Sampler(aniso ? SamplerWord(ANISOTROPIC, LINEAR, m.filter, WRAP, 16)
				: SamplerWord(LINEAR, LINEAR, m.filter, WRAP), m.bias, false));
			Rect(0, 0, SIZE, SIZE, 0.5f, 0.5f, corners, 4);
			const float got = End()[SIZE * 20 + 20][0];
			CHECK(got >= m.low && got <= m.high, "mip filter %u at level %g, bias %g%s: %g, expected %g to %g", m.filter, m.lod,
				m.bias, aniso ? ", anisotropic" : "", got, m.low, m.high);
			count++;
		}
	}
	// one texel a pixel or fewer: the magnifying filter; more: the minifying one
	for (u32 shrunk = 0; shrunk < 2; shrunk++)
	{
		const float extent = shrunk ? 1.5f * SIZE / TEXELS : 0.75f * SIZE / TEXELS;
		const float corners[4][4] = {{0, 0, 0, 0}, {extent, 0, 0, 0}, {0, extent, 0, 0}, {extent, extent, 0, 0}};
		Begin(nullptr, true);
		Use(State(PLAIN, NO_DEPTH_TEST));
		s_device.SetShader(GFXVK_PS, s_textured);
		s_device.SetTexture(GFXVK_PS, 0, &image, image.textureView);
		s_device.SetSampler(GFXVK_PS, 0, GfxVkD3d9_Sampler(SamplerWord(POINT, LINEAR, NONE, WRAP), 0, false));
		Rect(0, 0, SIZE, SIZE, 0.5f, 0.5f, corners, 4);
		const float(*pixels)[4] = End();
		u32 exact = 0;
		for (u32 i = 0; i < SIZE * SIZE; i++)
			for (const auto &texel : level0)
				exact += !memcmp(texel, pixels[i], 16);
		CHECK((exact > SIZE * SIZE * 9 / 10) == (shrunk == 1), "%s: %u of %u pixels are one texel's", shrunk ? "shrunk" : "enlarged",
			exact, SIZE * SIZE);
		count++;
	}
	GfxVkImage_Destroy(&image);

	// a cube map, six faces of one colour each: Direct3D 9 filters within a face, whatever the address mode
	CHECK(gfxVk.nonSeamlessCubes, "no VK_EXT_non_seamless_cube_map");
	GfxVkImageParms parms = {};
	parms.width = parms.height = TEXELS;
	parms.depth = parms.mipLevels = 1;
	parms.arrayLayers = 6;
	parms.cube = true;
	parms.samples = VK_SAMPLE_COUNT_1_BIT;
	parms.format = format.format;
	parms.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	CHECK(GfxVkImage_Create(&image, &parms), "cube: %s", gfxVk.error);
	const VkCommandBuffer faces = GfxVk_BeginFrame();
	for (u32 face = 0; face < 6; face++)
	{
		for (auto &texel : constant)
			for (float &value : texel)
				value = (float)face;
		Upload(faces, &image, 0, constant, sizeof(constant), face);
	}
	CHECK(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);
	for (u32 mode = WRAP; mode <= CLAMP; mode++)
	{
		// straight at the +x face, and past its four edges
		const float corners[4][4] = {{1, 1.5f, 1.5f, 0}, {1, 1.5f, -1.5f, 0}, {1, -1.5f, 1.5f, 0}, {1, -1.5f, -1.5f, 0}};
		Begin(nullptr, true);
		Use(State(PLAIN, NO_DEPTH_TEST));
		s_device.SetShader(GFXVK_PS, s_cube);
		s_device.SetTexture(GFXVK_PS, 0, &image, image.textureView);
		s_device.SetSampler(GFXVK_PS, 0, GfxVkD3d9_Sampler(SamplerWord(LINEAR, LINEAR, NONE, mode), 0, false));
		Rect(0, 0, SIZE, SIZE, 0.5f, 0.5f, corners, 4);
		const float(*pixels)[4] = End();
		u32 seen = 0;
		for (u32 y = 0; y < SIZE; y++)
		{
			for (u32 x = 0; x < SIZE; x++)
			{
				const float up = 1.5f - ((float)y + 0.5f) / SIZE * 3, z = 1.5f - ((float)x + 0.5f) / SIZE * 3;
				if (fabsf(fabsf(up) - fabsf(z)) < 0.01f && fabsf(z) > 1)
					continue;  // on the edge itself: either face
				const float face = fabsf(up) < 1 && fabsf(z) < 1 ? 0.0f : fabsf(up) > fabsf(z) ? (up > 0 ? 2.0f : 3.0f) : z > 0 ? 4.0f : 5.0f;
				CHECK(pixels[y * SIZE + x][0] == face, "cube, address mode %u, pixel (%u, %u): %g, expected face %g", mode, x, y,
					pixels[y * SIZE + x][0], face);
				seen |= 1u << (u32)face;
			}
		}
		CHECK(seen == 0x3D, "cube: faces %#x", seen);
		count++;
	}
	GfxVkImage_Destroy(&image);
	printf("samplers: %u cases\n", count);
}

// ---- vertex elements ---------------------------------------------------------------------------------------
static void TestVertices()
{
	// vertex type 10's elements (s_streamSourceInfo, Store 140499750): every element type, and both streams
	static const D3DVERTEXELEMENT9 elements[] = {{0, 0, 3, 0, 0, 0}, {0, 16, 4, 0, 10, 0}, {0, 20, 2, 0, 5, 0}, {0, 36, 5, 0, 3, 0},
		{0, 40, 5, 0, 6, 0}, {1, 0, 3, 0, 5, 1}, {1, 16, 1, 0, 5, 2}, {1, 24, 4, 0, 5, 3}, {0xFF, 0, 17, 0, 0, 0}};
	static const char *const inputs[] = {"color0", "texcoord0", "normal0", "tangent0", "texcoord1", "texcoord2", "texcoord3"};
	GfxVkVertexLayout layout;
	CHECK(GfxVkD3d9_VertexLayout(elements, &layout), "%s", gfxVk.error);
	CHECK(layout.attributeCount == 8 && layout.streamCount == 2, "%u attributes, %u streams", layout.attributeCount, layout.streamCount);
	const GfxVkVertexLayout *made = GfxVkVertexLayout_Create(&layout);
	u8 first[44], second[28];
	for (u8 &b : first)
		b = (u8)Random();
	for (u8 &b : second)
		b = (u8)Random();
	const float numbers[] = {1.5f, -2.25f, 1e6f, 3.0e-5f, 7, -8.5f, 0.1f, 42, -1};
	memcpy(first + 20, numbers, 12);
	memcpy(second, numbers + 3, 24);
	const auto color = [](const u8 *b, float *out) {  // D3DCOLOR: blue first in memory
		const float rgba[4] = {b[2] / 255.0f, b[1] / 255.0f, b[0] / 255.0f, b[3] / 255.0f};
		memcpy(out, rgba, 16);
	};
	const auto bytes = [](const u8 *b, float *out) {
		for (u32 k = 0; k < 4; k++)
			out[k] = b[k];
	};
	float expected[7][4] = {{}, {numbers[0], numbers[1], numbers[2], 1}, {}, {}, {}, {numbers[7], numbers[8], 0, 1}, {}};
	color(first + 16, expected[0]);
	bytes(first + 36, expected[2]);
	bytes(first + 40, expected[3]);
	memcpy(expected[4], numbers + 3, 16);
	color(second + 24, expected[6]);

	GfxVkShader *shaders[7];
	Begin(nullptr, true);
	Use(State(PLAIN, NO_DEPTH_TEST));
	s_device.SetVertexLayout(made);
	for (u32 n = 0; n < 7; n++)
	{
		shaders[n] = Shader((std::string("vs_3_0\ndcl_position v0\ndcl_") + inputs[n]
			+ " v1\ndcl_position o0\ndcl_texcoord0 o1\nmov o0, v0\nmov o1, v1\n").c_str());
		s_device.SetShader(GFXVK_VS, shaders[n]);
		GfxVkUpload a, b;
		CHECK(GfxVkUpload_Alloc(3 * sizeof(first), 4, &a) && GfxVkUpload_Alloc(3 * sizeof(second), 4, &b), "%s", gfxVk.error);
		for (u32 i = 0; i < 3; i++)
		{
			const float position[4] = {i == 1 ? 3.0f : -1.0f, i == 2 ? -3.0f : 1.0f, 0.5f, 1};
			memcpy(first, position, 16);
			memcpy((u8 *)a.data + i * sizeof(first), first, sizeof(first));
			memcpy((u8 *)b.data + i * sizeof(second), second, sizeof(second));
		}
		const int scissor[4] = {(int)n, 0, 1, 1};
		s_device.SetScissor(scissor);
		s_device.SetVertexBuffer(0, a.buffer, a.offset, sizeof(first));
		s_device.SetVertexBuffer(1, b.buffer, b.offset, sizeof(second));
		CHECK(s_device.Draw(3, 1, 0, 0), "draw: %s", gfxVk.error);
	}
	const float(*pixels)[4] = End();
	for (u32 n = 0; n < 7; n++)
		for (u32 k = 0; k < 4; k++)
			CHECK(fabsf(pixels[n][k] - expected[n][k]) <= 1e-6f * fmaxf(1, fabsf(expected[n][k])), "%s.%c is %.9g, expected %.9g",
				inputs[n], "xyzw"[k], pixels[n][k], expected[n][k]);
	static const D3DVERTEXELEMENT9 bad[][2] = {{{0, 0, 0, 0, 0, 0}, {0xFF, 0, 17, 0, 0, 0}}, {{0, 0, 3, 0, 13, 0}, {0xFF, 0, 17, 0, 0, 0}},
		{{9, 0, 3, 0, 0, 0}, {0xFF, 0, 17, 0, 0, 0}}};
	for (const auto &declaration : bad)
		CHECK(!GfxVkD3d9_VertexLayout(declaration, &layout), "an element the renderer doesn't have was accepted");
	printf("vertex elements: 7\n");
	GfxVkPipelines_Shutdown();
	for (GfxVkShader *shader : shaders)
		GfxVkShader_Destroy(shader);
}

int main()
{
	setvbuf(stdout, nullptr, _IOLBF, 0);
	if (!Start())
		return 1;
	TestBlend();
	TestSrgbWrites();
	TestDepthStencil();
	TestDepthBias();
	TestFormats();
	TestSamplers();
	TestVertices();
	// asked for again, a state is the same object
	const GfxVkD3d9RenderState state = State(PLAIN, NO_DEPTH_TEST);
	CHECK(GfxVkD3d9_States(&state) == GfxVkD3d9_States(&state), "a state made twice");
	CHECK(GfxVkD3d9_Sampler(0x1111101, 0, false) == GfxVkD3d9_Sampler(0x5111101, 0, false), "a sampler for each sRGB bit");
	CHECK(GfxVkD3d9_Sampler(0x1111101, 0, false) != GfxVkD3d9_Sampler(0x1111101, 0, true), "one sampler for both kinds");
	CHECK(GfxVkD3d9_Sampler(0x1111101, 0, false) != GfxVkD3d9_Sampler(0x1111101, 1, false), "one sampler for both biases");
	vk.DeviceWaitIdle(gfxVk.device);
	GfxVkD3d9_Shutdown();
	printf("state: %u checks, %s\n", s_checks, s_failures ? "FAILED" : "ok");
	return s_failures ? 1 : 0;
}
