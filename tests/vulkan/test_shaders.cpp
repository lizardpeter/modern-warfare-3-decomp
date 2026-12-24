// Tests of the Direct3D 9 shader converter (enhanced/gfx_vk/sm3_spirv.h) on a real Vulkan driver: each program is run
// converted, on the GPU (lavapipe in CI), and by the tests' own interpreter (sm3_interp.h), with the same inputs, and
// the results are compared. tests/vulkan/run.py builds and runs it; docs/shaders.md describes the method.
//
//   unit [spirv folder]        hand-written programs for every instruction, modifier and rule, with edge values, and
//                              randomly generated ones; the render states that became shader variants; the rasterizer
//                              conventions
//   zone <file> [folder]       the game's own shaders (tools/renderer/extract_shaders.py), and what they use
//   malformed [folder]         damaged and hand-made wrong programs: rejected with a reason, or converted to something
//                              valid, without a byte read outside the tokens
//
// The SPIR-V of what was converted goes to the folder, for spirv-val.
#include <float.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "gfx_device.h"
#include "sm3_spirv.h"

#include "sm3_asm.h"
#include "sm3_interp.h"

#include "capture.frag.h"
#include "capture.geom.h"
#include "capture_size.geom.h"

static int s_failures;
static const char *s_folder;
static u32 s_written;

static void Fail(const char *format, ...)
{
	if (++s_failures > 40)
		return;  // the count still tells
	va_list args;
	va_start(args, format);
	printf("FAIL ");
	vprintf(format, args);
	printf("\n");
	va_end(args);
}

#define CHECK(condition, ...) \
	do \
	{ \
		if (!(condition)) \
			Fail(__VA_ARGS__); \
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
static float RandomFloat(float low, float high) { return low + (high - low) * (float)(Random() >> 8) / 16777216.0f; }

static void WriteSpirv(const GfxVkSm3Shader *shader)
{
	if (!s_folder)
		return;
	char path[512];
	snprintf(path, sizeof(path), "%s/%05u.spv", s_folder, s_written++);
	FILE *f = fopen(path, "wb");
	if (!f || fwrite(shader->spirv, 4, shader->wordCount, f) != shader->wordCount || fclose(f))
		Fail("writing %s", path);
}

// ---- textures ----------------------------------------------------------------------------------------------
enum { KIND_2D = 2, KIND_CUBE = 3, KIND_VOLUME = 4 };  // D3DSAMPLER_TEXTURE_TYPE
enum { SIZE = 4, LEVELS = 3 };

// One texture of each kind for each sampler, with different contents, on both sides. The texels are 32-bit floats,
// filtered linearly within a level and clamped at the edges, so what a sample returns is a continuous function of the
// coordinate and a rounding error in it stays one in the result.
struct TestTexture
{
	std::vector<float> levels[LEVELS];  // rgba (a depth texture: one value) by layer, row, column
	u32 levelCount;
	GfxVkImage image;
};

struct TestTextures : Sm3Textures
{
	TestTexture textures[5][16];
	TestTexture mipped[16];       // 2D, with levels
	TestTexture depths[16];       // 2D, a depth format: reading one compares
	u32 depthSlots;               // samplers that have a depth texture bound
	bool useMips;

	static float Lerp(float a, float b, float t) { return a + (b - a) * t; }

	static int Clamp(int x, int size) { return x < 0 ? 0 : x >= size ? size - 1 : x; }

	// u * size - 0.5 as the texel before it and the weight of the one after
	static void Position(float u, int size, int *texel, float *weight)
	{
		float x = u * (float)size - 0.5f;
		x = x > -2.0f ? (x < (float)size + 1 ? x : (float)size + 1) : -2.0f;
		*texel = (int)floorf(x);
		*weight = x - floorf(x);
	}

	static void Fetch2D(const TestTexture *t, u32 level, int x, int y, float *out)
	{
		const int size = SIZE >> level;
		memcpy(out, &t->levels[level][(size_t)(Clamp(y, size) * size + Clamp(x, size)) * 4], 16);
	}

	static void Sample2D(const TestTexture *t, u32 level, const float *uv, float *out)
	{
		int x, y;
		float fx, fy, texels[4][4];
		Position(uv[0], SIZE >> level, &x, &fx);
		Position(uv[1], SIZE >> level, &y, &fy);
		for (int i = 0; i < 4; i++)
			Fetch2D(t, level, x + (i & 1), y + (i >> 1), texels[i]);
		for (int c = 0; c < 4; c++)
			out[c] = Lerp(Lerp(texels[0][c], texels[1][c], fx), Lerp(texels[2][c], texels[3][c], fx), fy);
	}

	static void SampleVolume(const TestTexture *t, const float *uvw, float *out)
	{
		int p[3];
		float f[3];
		for (int i = 0; i < 3; i++)
			Position(uvw[i], SIZE, &p[i], &f[i]);
		for (int c = 0; c < 4; c++)
		{
			float value = 0;
			for (int i = 0; i < 8; i++)
			{
				const int x = Clamp(p[0] + (i & 1), SIZE), y = Clamp(p[1] + (i >> 1 & 1), SIZE),
					z = Clamp(p[2] + (i >> 2), SIZE);
				const float weight = (i & 1 ? f[0] : 1 - f[0]) * (i >> 1 & 1 ? f[1] : 1 - f[1]) * (i >> 2 ? f[2] : 1 - f[2]);
				value += weight * t->levels[0][(size_t)((z * SIZE + y) * SIZE + x) * 4 + (size_t)c];
			}
			out[c] = value;
		}
	}

	// the face a direction meets and where, 0 to 1 (the cube map tables Direct3D and Vulkan share)
	static int Face(const float *d, float *s, float *t)
	{
		const float x = fabsf(d[0]), y = fabsf(d[1]), z = fabsf(d[2]);
		int face;
		float sc, tc, major;
		if (z >= x && z >= y)
		{
			face = d[2] < 0 ? 5 : 4;
			sc = d[2] < 0 ? -d[0] : d[0];
			tc = -d[1];
			major = z;
		}
		else if (y >= x)
		{
			face = d[1] < 0 ? 3 : 2;
			sc = d[0];
			tc = d[1] < 0 ? -d[2] : d[2];
			major = y;
		}
		else
		{
			face = d[0] < 0 ? 1 : 0;
			sc = d[0] < 0 ? d[2] : -d[2];
			tc = -d[1];
			major = x;
		}
		*s = (sc / major + 1) * 0.5f;
		*t = (tc / major + 1) * 0.5f;
		return face;
	}

	static void FaceDirection(int face, float s, float t, float *d)
	{
		const float sc = 2 * s - 1, tc = 2 * t - 1;
		const float table[6][3] = {{1, -tc, -sc}, {-1, -tc, sc}, {sc, 1, tc}, {sc, -1, -tc}, {sc, -tc, 1}, {-sc, -tc, -1}};
		memcpy(d, table[face], 12);
	}

	// Linear filtering across the faces' edges: a texel past an edge is the neighbouring face's, and past a corner,
	// where there is none, the average of the other three.
	static void SampleCube(const TestTexture *t, const float *d, float *out)
	{
		float s, v, fx, fy;
		int x, y;
		if (!(fabsf(d[0]) + fabsf(d[1]) + fabsf(d[2]) > 0))
		{
			memset(out, 0, 16);
			return;
		}
		const int face = Face(d, &s, &v);
		Position(s, SIZE, &x, &fx);
		Position(v, SIZE, &y, &fy);
		float texels[4][4];
		int missing = -1;
		for (int i = 0; i < 4; i++)
		{
			const int tx = x + (i & 1), ty = y + (i >> 1);
			const bool outX = tx < 0 || tx >= SIZE, outY = ty < 0 || ty >= SIZE;
			if (outX && outY)
			{
				missing = i;
				continue;
			}
			int f = face, fetchX = tx, fetchY = ty;
			if (outX || outY)
			{
				float direction[3], s2, t2;
				FaceDirection(face, ((float)tx + 0.5f) / SIZE, ((float)ty + 0.5f) / SIZE, direction);
				f = Face(direction, &s2, &t2);
				fetchX = Clamp((int)floorf(s2 * SIZE), SIZE);
				fetchY = Clamp((int)floorf(t2 * SIZE), SIZE);
			}
			memcpy(texels[i], &t->levels[0][(size_t)((f * SIZE + fetchY) * SIZE + fetchX) * 4], 16);
		}
		for (int c = 0; c < 4; c++)
		{
			if (missing >= 0)
			{
				float sum = 0;
				for (int i = 0; i < 4; i++)
					sum += i == missing ? 0 : texels[i][c];
				texels[missing][c] = sum / 3;
			}
			out[c] = Lerp(Lerp(texels[0][c], texels[1][c], fx), Lerp(texels[2][c], texels[3][c], fx), fy);
		}
	}

	void Sample(uint32_t slot, uint32_t kind, const float coord[SM3_LANES][4], int mode, const float *lod,
		const float ddx[SM3_LANES][4], const float ddy[SM3_LANES][4], float out[SM3_LANES][4]) override
	{
		for (int lane = 0; lane < SM3_LANES; lane++)
		{
			if (kind == KIND_CUBE)
			{
				SampleCube(&textures[KIND_CUBE][slot], coord[lane], out[lane]);
			}
			else if (kind == KIND_VOLUME)
			{
				SampleVolume(&textures[KIND_VOLUME][slot], coord[lane], out[lane]);
			}
			else if (depthSlots >> slot & 1)
			{
				// each of the four texels compared with z, the results filtered
				int x, y;
				float fx, fy, passed[4];
				Position(coord[lane][0], SIZE, &x, &fx);
				Position(coord[lane][1], SIZE, &y, &fy);
				const float z = coord[lane][2] > 0 ? (coord[lane][2] < 1 ? coord[lane][2] : 1.0f) : 0.0f;
				for (int i = 0; i < 4; i++)
					passed[i] = z <= depths[slot].levels[0][(size_t)(Clamp(y + (i >> 1), SIZE) * SIZE
						+ Clamp(x + (i & 1), SIZE))] ? 1.0f : 0.0f;
				for (int c = 0; c < 4; c++)
					out[lane][c] = Lerp(Lerp(passed[0], passed[1], fx), Lerp(passed[2], passed[3], fx), fy);
			}
			else if (useMips)
			{
				float dx[2], dy[2];
				for (int c = 0; c < 2; c++)
				{
					dx[c] = SIZE * (mode == 2 ? ddx[lane][c] : coord[lane | 1][c] - coord[lane & 2][c]);
					dy[c] = SIZE * (mode == 2 ? ddy[lane][c] : coord[lane | 2][c] - coord[lane & 1][c]);
				}
				const float rho = fmaxf(hypotf(dx[0], dx[1]), hypotf(dy[0], dy[1]));
				const float level = mode == 1 ? lod[lane] : log2f(rho) + (mode == 0 ? lod[lane] : 0);
				const int nearest = level > 0 ? (int)floorf(level + 0.5f) : 0;
				Sample2D(&mipped[slot], (u32)(nearest < LEVELS ? nearest : LEVELS - 1), coord[lane], out[lane]);
			}
			else
			{
				Sample2D(&textures[KIND_2D][slot], 0, coord[lane], out[lane]);
			}
		}
	}
};

static TestTextures s_textures;

static void CreateTexture(VkCommandBuffer cmd, TestTexture *t, u32 kind, u32 levels, bool depth)
{
	GfxVkImageParms parms = {};
	parms.format = depth ? VK_FORMAT_D32_SFLOAT : VK_FORMAT_R32G32B32A32_SFLOAT;
	parms.width = parms.height = SIZE;
	parms.depth = kind == KIND_VOLUME ? SIZE : 1;
	parms.mipLevels = levels;
	parms.arrayLayers = kind == KIND_CUBE ? 6 : 1;
	parms.cube = kind == KIND_CUBE;
	parms.samples = VK_SAMPLE_COUNT_1_BIT;
	parms.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT
		| (depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : 0);
	CHECK(GfxVkImage_Create(&t->image, &parms), "texture: %s", gfxVk.error);
	t->levelCount = levels;
	GfxVkImage_Transition(cmd, &t->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	const u32 channels = depth ? 1 : 4;
	for (u32 level = 0; level < levels; level++)
	{
		const u32 size = SIZE >> level;
		const u32 count = size * size * parms.depth * parms.arrayLayers * channels;
		t->levels[level].resize(count);
		for (float &value : t->levels[level])
			// some depths at the far plane, where a reference past it still passes
			value = depth ? (Random(4) ? RandomFloat(0.1f, 0.9f) : 1.0f) : RandomFloat(0, 1);
		GfxVkUpload upload;
		CHECK(GfxVkUpload_Alloc(count * 4, 16, &upload), "texels: %s", gfxVk.error);
		memcpy(upload.data, t->levels[level].data(), count * 4);
		VkBufferImageCopy region = {};
		region.bufferOffset = upload.offset;
		region.imageSubresource.aspectMask = depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
		region.imageSubresource.mipLevel = level;
		region.imageSubresource.layerCount = parms.arrayLayers;
		region.imageExtent = {size, size, parms.depth};
		vk.CmdCopyBufferToImage(cmd, upload.buffer, t->image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
	}
	GfxVkImage_Transition(cmd, &t->image, depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
		: VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

// ---- the device --------------------------------------------------------------------------------------------
enum { TARGET = 256, TARGETS = 4, SEEDS = 8, MORE_SEEDS = 200 };
static const float KILLED = -98765.0f;  // the clear colour: what a pixel nothing wrote reads as

static GfxVkImage s_color[TARGETS], s_depth;
static GfxVkBuffer s_readback[TARGETS], s_depthReadback;
static const GfxVkBlendState *s_blend;
static const GfxVkDepthStencilState *s_depthOff, *s_depthWrite;
static const GfxVkRasterizerState *s_raster;
static const GfxVkVertexLayout *s_layout;
static VkSampler s_sampler, s_compareSampler;
static GfxVkShader *s_captureGeom, *s_captureSizeGeom, *s_captureFrag, *s_passVs;
static GfxVkSm3Options s_options;

// the semantics of the 16 attribute locations, and the varying each is passed on as for pixel shader tests
struct Attribute
{
	const char *input;
	const char *output;
	u32 usage, index;          // of the varying
};
static const Attribute s_attributes[16] = {
	{"position0", "position0", 0, 0}, {"normal0", "normal0", 3, 0}, {"color0", "color0", 10, 0},
	{"color1", "color1", 10, 1}, {"depth0", "fog0", 11, 0}, {"texcoord0", "texcoord0", 5, 0},
	{"texcoord1", "texcoord1", 5, 1}, {"texcoord2", "texcoord2", 5, 2}, {"texcoord3", "texcoord3", 5, 3},
	{"texcoord4", "texcoord4", 5, 4}, {"texcoord5", "texcoord5", 5, 5}, {"texcoord6", "texcoord6", 5, 6},
	{"texcoord7", "texcoord7", 5, 7}, {"tangent0", nullptr, 0, 0}, {"blendweight0", nullptr, 0, 0},
	{"blendindices0", nullptr, 0, 0},
};

static std::vector<u32> Assemble(const std::string &text)
{
	std::string error;
	std::vector<u32> tokens = Sm3_Assemble(text, &error);
	if (tokens.empty())
		Fail("the assembler: %s in\n%s", error.c_str(), text.c_str());
	return tokens;
}

static bool StartDevice()
{
	GfxVkInitParms init = {};
	init.validation = true;
	if (!GfxVk_Init(&init))
	{
		printf("FAIL init: %s\n", gfxVk.error);
		return false;
	}
	s_options.precise = true;
	s_options.preserveInfNan = gfxVk.preserveInfNan;
	s_options.flushDenormals = gfxVk.flushDenormals;
	GfxVkImageParms parms = {};
	parms.width = parms.height = TARGET;
	parms.depth = parms.mipLevels = parms.arrayLayers = 1;
	parms.samples = VK_SAMPLE_COUNT_1_BIT;
	parms.format = VK_FORMAT_R32G32B32A32_SFLOAT;
	parms.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	for (u32 i = 0; i < TARGETS; i++)
	{
		CHECK(GfxVkImage_Create(&s_color[i], &parms), "target: %s", gfxVk.error);
		CHECK(GfxVkBuffer_Create(&s_readback[i], TARGET * TARGET * 16, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true),
			"readback: %s", gfxVk.error);
	}
	parms.format = VK_FORMAT_D32_SFLOAT;
	parms.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
		| VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	CHECK(GfxVkImage_Create(&s_depth, &parms), "depth: %s", gfxVk.error);
	CHECK(GfxVkBuffer_Create(&s_depthReadback, TARGET * TARGET * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true),
		"readback: %s", gfxVk.error);

	GfxVkBlendState blend = {};
	for (u32 i = 0; i < GFXVK_MAX_COLOR_TARGETS; i++)
		blend.targets[i].colorWriteMask = 0xF;
	s_blend = GfxVkBlendState_Create(&blend);
	GfxVkDepthStencilState depth = {};
	depth.depthCompare = VK_COMPARE_OP_ALWAYS;
	s_depthOff = GfxVkDepthStencilState_Create(&depth);
	depth.depthTest = depth.depthWrite = true;
	s_depthWrite = GfxVkDepthStencilState_Create(&depth);
	GfxVkRasterizerState raster = {};
	raster.polygonMode = VK_POLYGON_MODE_FILL;
	raster.cullMode = VK_CULL_MODE_NONE;
	raster.depthClip = true;
	s_raster = GfxVkRasterizerState_Create(&raster);
	GfxVkVertexLayout layout = {};
	layout.attributeCount = 16;
	for (u32 i = 0; i < 16; i++)
		layout.attributes[i] = {i, 0, VK_FORMAT_R32G32B32A32_SFLOAT, i * 16};
	layout.streamCount = 1;
	s_layout = GfxVkVertexLayout_Create(&layout);
	VkSamplerCreateInfo sampler = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
	sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
	sampler.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
	sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	sampler.maxLod = VK_LOD_CLAMP_NONE;
	s_sampler = GfxVkSampler_Create(&sampler);
	sampler.compareEnable = VK_TRUE;
	sampler.compareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
	s_compareSampler = GfxVkSampler_Create(&sampler);

	s_captureGeom = GfxVkShader_Create(GFXVK_GS, capture_geom, sizeof(capture_geom) / 4, nullptr, 0, 0);
	s_captureSizeGeom = GfxVkShader_Create(GFXVK_GS, capture_size_geom, sizeof(capture_size_geom) / 4, nullptr, 0, 0);
	s_captureFrag = GfxVkShader_Create(GFXVK_PS, capture_frag, sizeof(capture_frag) / 4, nullptr, 0, 0);
	std::string pass = "vs_3_0\n";
	std::string moves;
	u32 count = 0;
	for (u32 i = 0; i < 16; i++)
	{
		if (!s_attributes[i].output || count == 12)
			continue;
		// o0 to o11: one short of the varyings, so the fog coordinate shares the position's... has none here
		if (!strcmp(s_attributes[i].output, "fog0"))
			continue;
		const std::string n = std::to_string(count++);
		pass += std::string("dcl_") + s_attributes[i].input + " v" + n + "\ndcl_" + s_attributes[i].output + " o" + n + "\n";
		moves += "mov o" + n + ", v" + n + "\n";
	}
	const std::vector<u32> tokens = Assemble(pass + moves);
	GfxVkSm3Shader shader;
	CHECK(GfxVkSm3_Convert(tokens.data(), (u32)tokens.size(), &s_options, &shader), "%s", shader.error);
	s_passVs = GfxVkShader_CreateSm3(&shader);
	GfxVkSm3_Free(&shader);
	CHECK(s_captureGeom && s_captureSizeGeom && s_captureFrag && s_passVs, "shaders: %s", gfxVk.error);

	VkCommandBuffer cmd = GfxVk_BeginFrame();
	for (u32 slot = 0; slot < 16; slot++)
	{
		for (u32 kind = KIND_2D; kind <= KIND_VOLUME; kind++)
			CreateTexture(cmd, &s_textures.textures[kind][slot], kind, 1, false);
		CreateTexture(cmd, &s_textures.mipped[slot], KIND_2D, LEVELS, false);
		CreateTexture(cmd, &s_textures.depths[slot], KIND_2D, 1, true);
	}
	CHECK(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);
	return !s_failures;
}

static void BindTextures(GfxDevice *device, GfxVkStage stage, const GfxVkSm3Shader *shader, bool mips, u32 depthSlots)
{
	for (u32 i = 0; i < 16; i++)
	{
		if (!(shader->samplers >> i & 1))
			continue;
		const VkImageViewType type = shader->samplerTypes[i];
		TestTexture *t = type == VK_IMAGE_VIEW_TYPE_CUBE ? &s_textures.textures[KIND_CUBE][i]
			: type == VK_IMAGE_VIEW_TYPE_3D ? &s_textures.textures[KIND_VOLUME][i]
			: depthSlots >> i & 1 ? &s_textures.depths[i] : mips ? &s_textures.mipped[i] : &s_textures.textures[KIND_2D][i];
		device->SetTexture(stage, i, &t->image, VK_NULL_HANDLE);
		device->SetSampler(stage, i, t == &s_textures.depths[i] ? s_compareSampler : s_sampler);
	}
}

// ---- comparing ---------------------------------------------------------------------------------------------
struct Totals
{
	u32 programs, values, loose, differ, killedPixels;
	u32 undefined;             // pixels that did what neither API defines (Sm3Run): not compared
	u32 again;                 // cases looked at again with MORE_SEEDS runs
	u32 plain;                 // zero, infinite or not a number: a match there says less
	double worst;              // the largest difference as a part of what was allowed
};
static Totals s_totals;
static u32 s_seeds = SEEDS;
static bool s_fast;              // the converter's output as the game will use it: options.precise off
static bool s_lookAgain;         // the case differs with SEEDS runs

// What the interpreter gave, exactly and with each seed's errors, against what the GPU gave.
//
// An exact program (only moves, single additions and products, comparisons) must match to the bit, but for the sign of zero and
// results too small to be normal floats, which a GPU may flush. Otherwise the result may differ by what the errors
// Vulkan allows the inexact instructions amount to in this program with these inputs: the spread of the seeded runs,
// which is measured, not chosen, times 4, as eight random runs don't find the worst case. A result outside that
// is looked at again with MORE_SEEDS runs before it counts: eight can all land on one side of a shadow map comparison
// (or a branch) that the GPU's rounding puts on the other, about once in ten thousand values. A value whose spread is over
// 1% of it (a branch or a comparison next to its threshold) is still compared, but counted as loose.
static bool Matches(const float *runs, float got, bool exact)
{
	const float base = runs[0];
	s_totals.values++;
	if (s_fast && !isfinite(base))
		return true;
	s_totals.plain += base == 0 || !isfinite(base);
	if (exact)
		return isnan(base) ? isnan(got) : base == got || (fabsf(base) < FLT_MIN && fabsf(got) < FLT_MIN);
	float low = base, high = base;
	bool sameKind = true;
	for (u32 i = 0; i <= s_seeds; i++)
	{
		if (!isfinite(base) || !isfinite(runs[i]))
			sameKind &= isnan(base) ? isnan(runs[i]) : base == runs[i];
		low = fminf(low, runs[i]);
		high = fmaxf(high, runs[i]);
	}
	if (!sameKind)  // infinite or not a number depending on rounding
	{
		s_totals.loose++;
		return true;
	}
	if (!isfinite(base))
		return isnan(base) ? isnan(got) : base == got;
	const double spread = (double)high - low;
	double allowed = 4 * spread + 2.4e-7 * fabs((double)base) + FLT_MIN;
	// A driver may then regroup and cancel, which no error model bounds: a quarter of an 8-bit colour's step instead.
	if (s_fast)
		allowed += fmax(1, fabs((double)base)) / 1024;
	if (spread > 0.01 * fmax(fabs((double)base), 0.01))
		s_totals.loose++;
	if (!isfinite(got))
		return false;
	const double difference = fabs((double)got - base);
	if (difference / allowed > s_totals.worst && spread < 0.01 * fmax(fabs((double)base), 0.01))
		s_totals.worst = difference / allowed;
	return difference <= allowed;
}

struct Program
{
	std::string name;
	std::vector<u32> tokens;
	GfxVkSm3Shader shader;
	GfxVkShader *object;
	bool exact, mips, edges;      // how to compare; textures with levels; constants from the edge values
	bool smallInputs;             // inputs in a texture's range
	u32 depthSlots;
	GfxVkPixelVariant variant;
};

// One draw: a program with constants and inputs of its own.
struct Case
{
	const Program *program;
	float c[256][4];
	int i[16][4];
	u32 b;
	float vertices[SM3_LANES][16][4];  // vertex shaders: attributes; pixel shaders: base, d/dx, d/dy of each input
	bool back;
	u32 x, y;                          // where it is drawn
};

static const float s_edges[] = {0.0f, -0.0f, 1.0f, -1.0f, 0.5f, -2.5f, 3.75f, 100.0f, 1e20f, -1e30f, FLT_MAX, INFINITY,
	-INFINITY, NAN};

static void MakeCase(Case *c, const Program *program)
{
	c->program = program;
	const u32 profile = Random(4);
	for (auto &reg : c->c)
	{
		for (float &value : reg)
		{
			value = profile == 0 ? RandomFloat(0, 1) : profile == 1 ? RandomFloat(-1, 1) : profile == 2
				? RandomFloat(-4, 4) : (float)((int)Random(9) - 4) * 0.5f;
			if (program->edges)
				value = s_edges[Random(sizeof(s_edges) / 4)];
		}
	}
	for (auto &reg : c->i)
	{
		reg[0] = (int)Random(6);
		reg[1] = (int)Random(4);
		reg[2] = (int)Random(3);
		reg[3] = 0;
	}
	c->b = Random() >> 8;
	c->back = Random(2);
	for (u32 vertex = 0; vertex < SM3_LANES; vertex++)
	{
		for (auto &attribute : c->vertices[vertex])
		{
			for (float &value : attribute)
			{
				if (program->shader.stage == GFXVK_VS)
					value = RandomFloat(-2, 2);
				// pixel shader inputs: multiples of 1/64, which the rasterizer's interpolation gives exactly
				else if (vertex == 0)
					value = (float)((int)Random(program->smallInputs ? 65 : 257) - (program->smallInputs ? 0 : 128)) / 64;
				else
					value = (float)((int)Random(17) - 8) / 64;
			}
		}
	}
	if (program->mips && program->shader.stage == GFXVK_PS)
	{
		// gradients of 1/4, 1/2 and 1 in one direction each: levels 0, 1 and 2 of a texture four texels wide
		for (u32 i = 0; i < 16; i++)
		{
			const float step = (float)(1 << Random(3)) / SIZE;
			memset(c->vertices[1][i], 0, 16);
			memset(c->vertices[2][i], 0, 16);
			c->vertices[1][i][0] = step;
			c->vertices[2][i][1] = step;
			c->vertices[0][i][2] = 0.5f;
			c->vertices[0][i][3] = (float)Random(3);
		}
	}
}

static void Interpret(const Case *c, Sm3Run *run, u32 seed)
{
	const Program *program = c->program;
	run->tokens = program->tokens.data();
	run->count = (u32)program->tokens.size();
	run->c = c->c;
	run->i = c->i;
	run->b = c->b;
	run->seed = seed;
	run->textures = &s_textures;
	s_textures.useMips = program->mips;
	s_textures.depthSlots = program->depthSlots;
	memset(run->in, 0, sizeof(run->in));
	for (u32 i = 0; i < 16; i++)
	{
		if (program->shader.stage == GFXVK_VS)
		{
			// the semantic each location was given
			static const u32 semantics[16][2] = {{0, 0}, {3, 0}, {10, 0}, {10, 1}, {12, 0}, {5, 0}, {5, 1}, {5, 2}, {5, 3},
				{5, 4}, {5, 5}, {5, 6}, {5, 7}, {6, 0}, {1, 0}, {2, 0}};
			for (u32 lane = 0; lane < SM3_LANES; lane++)
				memcpy(run->in[semantics[i][0]][semantics[i][1]][lane], c->vertices[lane][i], 16);
			continue;
		}
		const Attribute *a = &s_attributes[i];
		if (!i || !a->output || a->usage == 11)
			continue;
		for (u32 lane = 0; lane < SM3_LANES; lane++)
			for (u32 k = 0; k < 4; k++)
				run->in[a->usage][a->index][lane][k] = c->vertices[0][i][k]
					+ c->vertices[1][i][k] * ((float)(lane & 1) + 0.5f) + c->vertices[2][i][k] * ((float)(lane >> 1) + 0.5f);
	}
	for (u32 lane = 0; lane < SM3_LANES; lane++)
	{
		run->position[lane][0] = (float)(c->x + (lane & 1));
		run->position[lane][1] = (float)(c->y + (lane >> 1));
	}
	run->face = c->back ? -1.0f : 1.0f;
	if (!Sm3_Interpret(run))
		Fail("%s: the interpreter: %s", program->name.c_str(), run->error);
}

static bool DrawCase(GfxDevice *device, const Case *c)
{
	const Program *program = c->program;
	const GfxVkStage stage = program->shader.stage;
	const u32 floats = program->shader.floatConstantCount;
	if (floats && !device->UploadStageConstants(stage, 0, c->c, floats * 16))
		return false;
	if (program->shader.intConstants || program->shader.boolConstants)
	{
		GfxVkSm3IntBlock block = {};
		memcpy(block.i, c->i, sizeof(block.i));
		block.b = c->b;
		if (!device->UploadStageConstants(stage, 1, &block, sizeof(block)))
			return false;
	}
	BindTextures(device, stage, &program->shader, program->mips, program->depthSlots);
	GfxVkUpload vertices;
	if (!GfxVkUpload_Alloc(sizeof(c->vertices), 16, &vertices))
		return false;
	if (stage == GFXVK_VS)
	{
		memcpy(vertices.data, c->vertices, sizeof(c->vertices));
		const int rect[4] = {(int)c->x, (int)c->y, 4, 16};
		device->SetViewport(rect, 0, 1);
		device->SetVertexBuffer(0, vertices.buffer, vertices.offset, 256);
		return device->Draw(4, 1, 0, 0);
	}
	// A right triangle with four-pixel legs from the cell's corner: it covers the corner's 2x2 quad, and its attributes
	// are the case's base and gradients. Clockwise on the screen, or not.
	float (*out)[16][4] = (float (*)[16][4])vertices.data;
	for (u32 v = 0; v < 3; v++)
	{
		const u32 corner = v && c->back ? 3 - v : v;
		const float dx = corner == 1 ? 4.0f : 0.0f, dy = corner == 2 ? 4.0f : 0.0f;
		for (u32 i = 1; i < 16; i++)
			for (u32 k = 0; k < 4; k++)
				out[v][i][k] = c->vertices[0][i][k] + c->vertices[1][i][k] * dx + c->vertices[2][i][k] * dy;
		out[v][0][0] = ((float)c->x + dx) / TARGET * 2 - 1;
		out[v][0][1] = 1 - ((float)c->y + dy) / TARGET * 2;
		out[v][0][2] = 0.5f;
		out[v][0][3] = 1;
	}
	const int rect[4] = {0, 0, TARGET, TARGET};
	device->SetViewport(rect, 0, 1);
	device->SetVertexBuffer(0, vertices.buffer, vertices.offset, 256);
	return device->Draw(3, 1, 0, 0);
}

static void Report(const Case *c, const char *what, u32 lane, u32 component, const float *runs, float got)
{
	if (!c->program->exact && s_seeds == SEEDS)
	{
		s_lookAgain = true;
		return;
	}
	float low = runs[0], high = runs[0];
	for (u32 i = 1; i <= s_seeds; i++)
	{
		low = fminf(low, runs[i]);
		high = fmaxf(high, runs[i]);
	}
	s_totals.differ++;
	Fail("%s: %s.%c of lane %u: %.9g, the interpreter has %.9g (%.9g to %.9g)", c->program->name.c_str(), what,
		"xyzw"[component], lane, got, runs[0], low, high);
}

static void CompareRuns(const Case *c)
{
	static Sm3Run runs[MORE_SEEDS + 1];
	const Program *program = c->program;
	for (u32 i = 0; i <= s_seeds; i++)
	{
		if (program->exact && i)
			break;
		Interpret(c, &runs[i], i);
	}
	if (program->exact)
		for (u32 i = 1; i <= s_seeds; i++)
			runs[i] = runs[0];
	float values[MORE_SEEDS + 1];
	const auto texel = [](const GfxVkBuffer *buffer, u32 x, u32 y) {
		return (const float *)buffer->allocation.mapped + (y * TARGET + x) * 4;
	};
	if (program->shader.stage == GFXVK_VS)
	{
		for (u32 lane = 0; lane < SM3_LANES; lane++)
		{
			for (u32 usage = 0; usage < 14; usage++)
			{
				for (u32 index = 0; index < 16; index++)
				{
					const bool isPosition = !usage && !index, isSize = usage == 4 && !index;
					const u8 location = isPosition || isSize ? 0 : GfxVkSm3_VaryingLocation(usage, index);
					if (location == 0xFF || (isSize && !program->shader.writesPointSize))
						continue;
					const u32 row = isPosition ? 0 : isSize ? 15 : 1u + location;
					const float *got = texel(&s_readback[0], c->x + lane, c->y + row);
					for (u32 k = 0; k < (isSize ? 1 : 4); k++)
					{
						for (u32 i = 0; i <= s_seeds; i++)
							values[i] = runs[i].out[usage][index][lane][k];
						if (!Matches(values, got[k], program->exact))
						{
							char what[32];
							snprintf(what, sizeof(what), "usage %u index %u", usage, index);
							Report(c, what, lane, k, values, got[k]);
							return;
						}
					}
				}
			}
		}
		return;
	}
	for (u32 lane = 0; lane < SM3_LANES; lane++)
	{
		const u32 x = c->x + (lane & 1), y = c->y + (lane >> 1);
		bool undefined = false;
		for (u32 i = 0; i <= s_seeds; i++)
			undefined |= runs[i].undefined[lane];
		if (undefined)
		{
			s_totals.undefined++;
			continue;
		}
		u32 killed = 0;
		for (u32 i = 0; i <= s_seeds; i++)
			killed += runs[i].killed[lane];
		u32 first = 0;
		while (first < 3 && !(program->shader.colorOutputs >> first & 1))
			first++;
		const bool gotKilled = texel(&s_readback[first], x, y)[0] == KILLED;
		s_totals.killedPixels += gotKilled;
		if (killed && killed <= s_seeds)
		{
			s_totals.loose++;  // on the edge of texkill's threshold
			continue;
		}
		if (gotKilled != (killed != 0))
		{
			if (!program->exact && s_seeds == SEEDS)
			{
				s_lookAgain = true;
				return;
			}
			s_totals.differ++;
			Fail("%s: lane %u is %s, the interpreter's is %s", program->name.c_str(), lane, gotKilled ? "killed" : "drawn",
				killed ? "killed" : "drawn");
			return;
		}
		if (gotKilled)
			continue;
		for (u32 target = 0; target < TARGETS; target++)
		{
			if (!(program->shader.colorOutputs >> target & 1))
				continue;
			const float *got = texel(&s_readback[target], x, y);
			for (u32 k = 0; k < 4; k++)
			{
				for (u32 i = 0; i <= s_seeds; i++)
					values[i] = runs[i].color[target][lane][k];
				if (!Matches(values, got[k], program->exact))
				{
					char what[8];
					snprintf(what, sizeof(what), "oC%u", target);
					Report(c, what, lane, k, values, got[k]);
					return;
				}
			}
		}
		if (program->shader.writesDepth)
		{
			for (u32 i = 0; i <= s_seeds; i++)
				values[i] = runs[i].depth[lane];
			const float got = ((const float *)s_depthReadback.allocation.mapped)[y * TARGET + x];
			if (!Matches(values, got, program->exact))
			{
				Report(c, "oDepth", lane, 0, values, got);
				return;
			}
		}
	}
}

static void CompareCase(const Case *c)
{
	const Totals before = s_totals;
	s_lookAgain = false;
	CompareRuns(c);
	if (!s_lookAgain)
		return;
	s_totals = before;
	s_totals.again++;
	s_seeds = MORE_SEEDS;
	CompareRuns(c);
	s_seeds = SEEDS;
}

// Draws the cases, all of one stage, and compares them. The caller keeps them few enough for the target and the ring.
static void RunCases(const std::vector<Case> &cases)
{
	if (cases.empty())
		return;
	const bool pixel = cases[0].program->shader.stage == GFXVK_PS;
	VkCommandBuffer cmd = GfxVk_BeginFrame();
	GfxDevice device;
	device.Begin(cmd);
	const float clear[4] = {KILLED, KILLED, KILLED, KILLED};
	for (GfxVkImage &image : s_color)
		device.ClearColor(&image, clear);
	device.ClearDepthStencil(&s_depth, true, 1, false, 0);
	device.SetVertexLayout(s_layout);
	const int full[4] = {0, 0, TARGET, TARGET};
	device.SetScissor(full);
	device.SetTopology(pixel ? VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST : VK_PRIMITIVE_TOPOLOGY_POINT_LIST);
	for (const Case &c : cases)
	{
		const Program *p = c.program;
		u32 targets = 1;
		while (pixel && p->shader.colorOutputs >> targets)
			targets++;
		GfxVkImage *images[TARGETS];
		for (u32 i = 0; i < TARGETS; i++)
			images[i] = &s_color[i];
		device.SetRenderTargets(targets, images, pixel && p->shader.writesDepth ? &s_depth : nullptr);
		device.SetRenderStates(s_blend, pixel && p->shader.writesDepth ? s_depthWrite : s_depthOff, s_raster, 0);
		device.SetShader(GFXVK_VS, pixel ? s_passVs : p->object);
		device.SetShader(GFXVK_GS, pixel ? nullptr : p->shader.writesPointSize ? s_captureSizeGeom : s_captureGeom);
		device.SetShader(GFXVK_PS, pixel ? p->object : s_captureFrag);
		GfxVkPixelVariant variant = p->variant;
		device.SetPixelVariant(&variant);
		CHECK(DrawCase(&device, &c), "%s: draw: %s", p->name.c_str(), gfxVk.error);
	}
	for (u32 i = 0; i < TARGETS; i++)
		device.CopyImageToBuffer(&s_color[i], &s_readback[i]);
	device.CopyImageToBuffer(&s_depth, &s_depthReadback);
	device.End();
	CHECK(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);
	vk.DeviceWaitIdle(gfxVk.device);
	for (const Case &c : cases)
		CompareCase(&c);
}

static bool Convert(Program *p)
{
	if (!GfxVkSm3_Convert(p->tokens.data(), (u32)p->tokens.size(), &s_options, &p->shader))
	{
		Fail("%s: not converted: %s", p->name.c_str(), p->shader.error);
		return false;
	}
	WriteSpirv(&p->shader);
	if (p->shader.stage == GFXVK_VS && p->shader.floatConstantCount)
	{
		// the variant that draws several models (engine/test_draw.cpp draws with one): for spirv-val, and as it says
		GfxVkSm3Options options = s_options;
		options.constantCopies = 16;
		options.constantStride = p->shader.floatConstantCount;
		GfxVkSm3Shader instanced;
		if (!GfxVkSm3_Convert(p->tokens.data(), (u32)p->tokens.size(), &options, &instanced)
			|| instanced.floatConstantCount != p->shader.floatConstantCount || instanced.bindingCount != p->shader.bindingCount)
			Fail("%s: not converted with copies of the constants: %s", p->name.c_str(), instanced.error);
		else
			WriteSpirv(&instanced);
		GfxVkSm3_Free(&instanced);
	}
	p->object = GfxVkShader_CreateSm3(&p->shader);
	if (!p->object)
	{
		Fail("%s: %s", p->name.c_str(), gfxVk.error);
		return false;
	}
	if (!p->variant.alphaFunc)
		p->variant.alphaFunc = VK_COMPARE_OP_ALWAYS;
	return true;
}

// Converts, draws and compares programs, `each` cases of each, a target's worth at a time.
static void RunPrograms(std::vector<Program> *programs, u32 each)
{
	for (u32 stage = 0; stage < 2; stage++)
	{
		std::vector<Case> cases;
		std::vector<Program *> live;
		// cells of 4x4 pixels, or of 4 vertices by 16 rows; and few enough constants for the ring
		const u32 limit = stage == GFXVK_PS ? 2048 : 64 * (TARGET / 16);
		const auto flush = [&]() {
			RunCases(cases);
			cases.clear();
			// the pipelines too: thousands of a software driver's take gigabytes
			GfxVkPipelines_Shutdown();
			for (Program *p : live)
			{
				GfxVkShader_Destroy(p->object);
				p->object = nullptr;
				GfxVkSm3_Free(&p->shader);
			}
			live.clear();
		};
		for (Program &p : *programs)
		{
			if (p.tokens.empty() || (p.tokens[0] >> 16 == 0xFFFF) != (stage == GFXVK_PS) || !Convert(&p))
				continue;
			s_totals.programs++;
			live.push_back(&p);
			for (u32 i = 0; i < each; i++)
			{
				const u32 cell = (u32)cases.size();
				cases.emplace_back();
				MakeCase(&cases.back(), &p);
				cases.back().x = cell % 64 * 4;
				cases.back().y = stage == GFXVK_PS ? cell / 64 * 4 : cell / 64 * 16;
			}
			if (cases.size() + each > limit)
				flush();
		}
		flush();
	}
}

static void PrintTotals(const char *what)
{
	printf("%s: %u programs, %u values compared, %u differ; %u loose; %u zero or not finite; %u killed pixels; the largest "
		"difference %.0f%% of what was allowed; %u cases looked at again; %u pixels undefined\n", what, s_totals.programs, s_totals.values, s_totals.differ, s_totals.loose,
		s_totals.plain,
		s_totals.killedPixels, s_totals.worst * 100, s_totals.again,
		s_totals.undefined);
}

// ---- hand-written programs ---------------------------------------------------------------------------------
static void Add(std::vector<Program> *programs, const std::string &text, bool exact, bool edges = false, bool mips = false,
	u32 depthSlots = 0)
{
	Program p = {};
	p.name = text;
	for (char &c : p.name)
		if (c == '\n')
			c = ';';
	p.tokens = Assemble(text);
	p.exact = exact;
	p.edges = edges;
	p.mips = mips;
	p.smallInputs = mips || depthSlots;
	p.depthSlots = depthSlots;
	programs->push_back(p);
}

// Every arithmetic instruction with several operand forms, in both kinds of shader where both have it.
static void AddArithmetic(std::vector<Program> *programs)
{
	struct Form
	{
		const char *name;
		u32 sources;
		bool scalar[3];      // the operand must replicate a component
		const char *mask;    // the widest it can write
		bool exact, vs, ps;
	};
	static const Form forms[] = {
		{"mov", 1, {}, "xyzw", true, true, true}, {"add", 2, {}, "xyzw", true, true, true},
		{"sub", 2, {}, "xyzw", true, true, true}, {"mul", 2, {}, "xyzw", true, true, true},
		{"mad", 3, {}, "xyzw", true, true, true}, {"dp3", 2, {}, "xyzw", false, true, true},
		{"dp4", 2, {}, "xyzw", false, true, true}, {"min", 2, {}, "xyzw", true, true, true},
		{"max", 2, {}, "xyzw", true, true, true}, {"slt", 2, {}, "xyzw", true, true, false},
		{"sge", 2, {}, "xyzw", true, true, false}, {"abs", 1, {}, "xyzw", true, true, true},
		{"frc", 1, {}, "xyzw", true, true, true}, {"lrp", 3, {}, "xyzw", true, true, true},
		{"crs", 2, {}, "xyz", true, true, true}, {"dst", 2, {}, "xyzw", true, true, false},
		{"cmp", 3, {}, "xyzw", true, false, true}, {"dp2add", 3, {false, false, true}, "xyzw", false, false, true},
		{"rcp", 1, {true}, "xyzw", false, true, true}, {"rsq", 1, {true}, "xyzw", false, true, true},
		{"exp", 1, {true}, "xyzw", false, true, true}, {"log", 1, {true}, "xyzw", false, true, true},
		{"expp", 1, {true}, "xyzw", false, true, true}, {"logp", 1, {true}, "xyzw", false, true, true},
		{"pow", 2, {true, true}, "xyzw", false, true, true}, {"nrm", 1, {}, "xyzw", false, true, true},
		{"lit", 1, {}, "xyzw", false, true, false},
	};
	static const char *const modifiers[][2] = {{"", ""}, {"-", ""}, {"", "_abs"}, {"-", "_abs"}};
	static const char *const swizzles[] = {"", ".wzyx", ".yyxz", ".zxyw"};
	static const char *const scalars[] = {".x", ".y", ".z", ".w"};
	static const char *const masks[] = {"", ".x", ".yz", ".xw", ".xyz", ".w"};
	for (const Form &f : forms)
	{
		for (u32 variation = 0; variation < 12; variation++)
		{
			const bool pixel = f.vs && f.ps ? variation & 1 : f.ps;
			std::string text = pixel ? "ps_3_0\ndcl_texcoord0 v0\n" : "vs_3_0\ndcl_texcoord0 v0\ndcl_position o0\ndcl_texcoord0 o1\n";
			text += "def c5, 0.25, -3, 0, 2\nmov r0, c3\n";
			if (!pixel)
				text += "mov o0, v0\n";
			std::string mask = masks[Random(6)];
			if (variation < 2)
				mask = "";
			if (!strcmp(f.mask, "xyz") && (mask.empty() || mask.find('w') != std::string::npos))
				mask = ".xyz";
			text += std::string(f.name) + (variation % 4 == 3 ? "_sat" : variation % 4 == 1 ? "_pp" : "") + " r0" + mask;
			for (u32 s = 0; s < f.sources; s++)
			{
				const char *const *m = modifiers[variation < 2 ? 0 : Random(4)];
				const char *const swizzle = f.scalar[s] ? scalars[Random(4)] : variation < 2 ? "" : swizzles[Random(4)];
				text += std::string(", ") + m[0] + (variation > 6 && s == 1 ? "c5" : "c" + std::to_string(s)) + m[1] + swizzle;
			}
			text += pixel ? "\nmov oC0, r0\n" : "\nmov o1, r0\n";
			Add(programs, text, f.exact, true);         // with infinities, NaN, zeros
			if (variation < 6)
				Add(programs, text, f.exact, false);    // with ordinary values
		}
	}
	// their arguments stay small: neither the original hardware nor Vulkan promises anything for large angles
	Add(programs, "vs_3_0\ndcl_position v0\ndcl_position o0\ndcl_texcoord0 o1\nmov o0, v0\nsincos r0.xy, v0.y\nsincos r1.y, -v0.w\n"
		"mov r1.xzw, c0\nmov r0.zw, c0\nadd o1, r0, r1\n", false);
	Add(programs, "ps_3_0\ndcl_texcoord0 v0\nmov r0, c0\nsincos r0.x, v0.y\nsincos_sat r0.y, v0.z\nmov oC0, r0\n", false);
	Add(programs, "vs_2_0\ndcl_position v0\ndef c8, 1,2,3,4\ndef c9, 1,2,3,4\nmov oPos, v0\nsincos r0.xy, v0.x, c8, c9\n"
		"mov oT0, r0.xyxy\n", false);
	Add(programs, "vs_2_0\ndcl_position v0\nmov oPos, v0\nsgn oT0, v0, r1, r2\nsgn oT1, c0, r1, r2\n", true);
	// matrices, by constants and by registers
	static const char *const matrices[] = {"m4x4 r0, v0, c2", "m4x3 r0.xyz, v0, c2", "m3x4 r0, v0, c2",
		"m3x3 r0.xyz, v0, c2", "m3x2 r0.xy, v0, c2", "m4x4 r0.xz, -v0.yzwx, c2", "m3x3 r0.xyz, v0, r1"};
	for (const char *m : matrices)
	{
		Add(programs, std::string("vs_3_0\ndcl_position v0\ndcl_position o0\ndcl_texcoord0 o1\nmov o0, v0\nmov r0, c0\nmov r1, c1\n"
			"mov r2, c2\nmov r3, c3\n") + m + "\nmov o1, r0\n", false);
		Add(programs, std::string("ps_3_0\ndcl_texcoord0 v0\nmov r0, c0\nmov r1, c1\nmov r2, c2\nmov r3, c3\n") + m
			+ "\nmov oC0, r0\n", false);
	}
}

static void AddFeatures(std::vector<Program> *programs)
{
	const std::string vs = "vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_position o0\ndcl_texcoord0 o1\nmov o0, v0\n";
	const std::string ps = "ps_3_0\ndcl_texcoord0 v0\ndcl_texcoord1 v1\n";
	// predicates: setp, a predicated setp, components, negation, on texkill
	Add(programs, vs + "setp_gt p0, v0, v1\n(p0) mov r0, c0\n(!p0) mov r0, c1\n(p0.wzyx) add_sat r0.xz, r0, c2\nmov o1, r0\n", true);
	Add(programs, vs + "setp_le p0.xy, v0, v1\nsetp_ne p0.zw, v0, c0\n(!p0.x) setp_eq p0.yw, v0, v0\nmov r0, c3\n(p0.y) mov r0.xyz, c0\n"
		"(!p0.wwww) mul r0.w, r0, c1\nmov o1, r0\n", true);
	Add(programs, ps + "setp_lt p0, v0, v1\nmov r0, c0\n(p0) mov r0, c1\n(p0.xxyy) texkill r0\nmov oC0, r0\n", true);
	// relative constants, with a def among them, out of range too
	Add(programs, vs + "def c7, 7, 17, 27, 37\nmova a0, v1\nmov r0, c[a0.x + 6]\nadd r0, r0, c[a0.w + 9].wzyx\nadd r0, r0, -c[a0.y+254]_abs\n"
		"add r0, r0, c[a0.z]\nmov o1, r0\n", true);
	Add(programs, "vs_2_0\ndcl_position v0\nmova a0.x, v0.x\nmov oPos, v0\nmov oT0, c[a0.x + 3]\nm4x4 oT1, v0, c[a0.x + 8]\n", false);
	// relative inputs and outputs
	Add(programs, "vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_texcoord1 v2\ndcl_position o0\ndcl_texcoord0 o1\ndcl_texcoord1 o2\n"
		"dcl_texcoord2 o3\ndefi i1, 3, 0, 1, 0\nmov o0, v0\nloop aL, i1\nmov r0, v[aL]\nmad o[aL + 1], r0, c[aL], c1\nendloop\n", true);
	Add(programs, "ps_3_0\ndcl_texcoord0 v0\ndcl_texcoord1 v1.xyz\ndcl_color0 v2\ndefi i0, 3, 0, 1, 0\ndef c9, 0,0,0,0\nmov r0, c9\n"
		"loop aL, i0\nmad r0, r0, c0, v[aL]\nendloop\nmov oC0, r0\n", true);
	// flow control: ifs on booleans, comparisons, predicates; else; nested
	for (const char *comparison : {"gt", "eq", "ge", "lt", "ne", "le"})
	{
		const std::string body = std::string("mov r0, c0\nif_") + comparison + " v0.x, c1.y\nmov r0, c2\nif_" + comparison
			+ " v0.y, -v0.z\nadd r0.xy, r0, c3\nelse\nadd r0.zw, r0, c3\nendif\nelse\nmul r0, r0, c4\nendif\n";
		Add(programs, vs + body + "mov o1, r0\n", true, false);
		Add(programs, ps + body + "mov oC0, r0\n", true, true);
	}
	Add(programs, vs + "defb b3, true\ndefb b4, false\nmov r0, c0\nif b3\nadd r0, r0, c1\nendif\nif !b4\nadd r0, r0, c2\nendif\n"
		"if b4\nmov r0, c5\nendif\nif b1\nadd r0, r0, c3\nelse\nadd r0, r0, c4\nendif\nif !b2\nmul r0, r0, c1\nendif\nmov o1, r0\n", true);
	Add(programs, vs + "setp_ge p0, v0, c0\nmov r0, c1\nif p0.y\nadd r0, r0, c2\nendif\nif !p0.z\nadd r0, r0, c3\nendif\nmov o1, r0\n", true);
	// loops: counts from constants, aL with its start and step, nested, breaks of each kind
	const std::string loops[] = {
		"mov r0, c0\nrep i0\nmad r0, r0, c1, c2\nendrep\n",
		"defi i5, 4, 0, 0, 0\nmov r0, c0\nrep i5\nadd r0, r0, c2\nif_gt r0.x, c3.y\nbreak\nendif\nadd r0.y, r0, c1\nendrep\n",
		"defi i5, 7, 0, 0, 0\nmov r0, c0\nrep i5\nadd r0, r0, c2_abs\nbreak_gt r0.x, c3_abs.y\nadd r0.y, r0, c1\nendrep\n",
		"mov r0, c0\nrep i0\nrep i1\nadd r0, r0, c1\nbreak_lt r0.y, c2.x\nendrep\nadd r0.w, r0, c3\nbreak_ge r0.w, c4.x\nendrep\n",
		"defi i5, 5, 0, 0, 0\nmov r0, c0\nrep i5\nadd r0, r0, c1\nsetp_gt p0, r0, c2\nbreakp p0.x\nadd r0, r0, c3\nbreakp !p0.y\nendrep\n",
		"defi i5, 300, 0, 0, 0\ndefi i6, -2, 0, 0, 0\nmov r0, c0\nrep i5\nadd r0, r0, c1\nendrep\nrep i6\nmov r0, c2\nendrep\n",
	};
	for (const std::string &loop : loops)
	{
		Add(programs, vs + loop + "mov o1, r0\n", true);
		Add(programs, ps + loop + "add oC0, r0, v0\n", true);
	}
	Add(programs, vs + "defi i5, 3, 2, -1, 0\nmov r0, c0\nloop aL, i0\nadd r0, r0, c[aL]\nloop aL, i5\nmad r0, r0, c[aL + 8], c1\nendloop\n"
		"add r0, r0, c[aL + 4]\nendloop\nmov o1, r0\n", true);
	// subroutines, called from each other, conditionally, in a loop whose aL they use
	Add(programs, vs + "defi i5, 3, 1, 2, 0\nmov r0, c0\ncall l0\ncallnz l1, b0\ncallnz l1, !b1\nsetp_gt p0, v0, v1\ncallnz l0, p0.x\n"
		"loop aL, i5\ncall l2\nendloop\nmov o1, r0\nret\nlabel l0\nadd r0, r0, c1\ncall l1\nret\nlabel l1\nmul r0, r0, c2\nret\n"
		"label l2\nadd r0, r0, c[aL]\nif_gt r0.x, c3.x\nadd r0.y, r0, c4\nendif\nret\n", true);
	Add(programs, ps + "mov r0, c0\ncall l3\nmov oC0, r0\nret\nlabel l3\nif_gt v0.x, c1.x\nadd r0, r0, v1\nendif\nret\n", true);
	// kills
	Add(programs, ps + "add r0, v0, c0\ntexkill r0\nmov oC0, c1\n", true);
	Add(programs, ps + "texkill v0.xy\ntexkill v1.w\nmov oC0, v0\n", true);
	Add(programs, "ps_2_0\ndcl t0\ndcl v0\ntexkill t0\nmov oC0, v0\n", true);
	// position, face, depth, several targets
	Add(programs, "ps_3_0\ndcl vPos.xy\ndcl vFace\ndef c1, 0, 1, 2, 3\nmov r0.xy, vPos\ncmp r0.zw, vFace.x, c1.xyzw, c1.wzyx\nmov oC0, r0\n", true);
	Add(programs, ps + "mov oC0, v0\nadd oDepth, v0.x, c0.y\nmov oC1, v1\nmul oC2, v0, c1\nmov oC3, c2\n", true);
	Add(programs, "ps_2_0\ndcl t0\nmov oC0, t0\nmov oDepth, t0.w\n", true);
	// gradients, linear and not
	Add(programs, ps + "dsx r0, v0\ndsy r1, -v1.wzyx\nmad oC0, r0, c0, r1\n", true);
	Add(programs, ps + "mul r0, v0, v1\ndsx r1, r0\ndsy r2, r0\nadd oC0, r1, r2\n", false);
	// packed semantics, partial inputs, a semantic the vertex shader hasn't got
	Add(programs, "vs_3_0\ndcl_position v0\ndcl_color0 v1\ndcl_position o0\ndcl_texcoord3 o1.xy\ndcl_texcoord4 o1.zw\ndcl_color1 o2.w\n"
		"dcl_fog o2.x\ndcl_normal o3.xyz\ndcl_texcoord7 o4\ndcl_tangent o5\ndcl_binormal o6.yzw\nmov o0, v0\nmov o1, v1\nmov o2, v0\n"
		"mov o3, c0\nmov o4, c1\nmov o5, c2\nmov o6, c3\n", true);
	Add(programs, "ps_3_0\ndcl_texcoord3 v0.xy\ndcl_texcoord4 v0.zw\ndcl_texcoord5_centroid v1.x\ndcl_texcoord5_centroid v2.yzw\n"
		"dcl_color0 v3\ndcl_color1 v4.w\ndcl_normal v5\ndcl_fog v6\ndcl_tangent v7\ndcl_texcoord7 v8\nadd r0, v0, v1\nadd r0, r0, v2\n"
		"mad r0, r0, v3, v4\nadd r0, r0, v5\nadd r0, r0, v6\nadd r0, r0, v7\nadd oC0, r0, v8\n", true);
	// every attribute
	Add(programs, "vs_3_0\ndcl_position v0\ndcl_normal v1\ndcl_color0 v2\ndcl_color1 v3\ndcl_depth v4\ndcl_texcoord0 v5\ndcl_texcoord1 v6\n"
		"dcl_texcoord2 v7\ndcl_texcoord3 v8\ndcl_texcoord4 v9\ndcl_texcoord5 v10\ndcl_texcoord6 v11\ndcl_texcoord7 v12\ndcl_tangent v13\n"
		"dcl_blendweight v14\ndcl_blendindices v15\ndcl_position o0\ndcl_texcoord0 o1\ndcl_texcoord1 o2\ndcl_texcoord2 o3\ndcl_texcoord3 o4\n"
		"mov o0, v0\nmad o1, v1, v2, v3\nmad o2, v4, v5, v6\nmad o3, v7, v8, v9\nmad r0, v10, v11, v12\nmad o4, v13, v14, v15\nadd o1, v1, r0\n", true);
	// shader model 2: the fixed outputs, colours clamped, fog, point size
	Add(programs, "vs_2_x\ndcl_position v0\ndcl_color0 v1\nmov oPos, v0\nmov oFog, v1.y\nmov oPts, v0.z\nmov oD0, v1\nmov oD1.xyz, v0\n"
		"mov oT0, v1\nmov oT7.xy, v0\n", true);
	Add(programs, "vs_3_0\ndcl_position v0\ndcl_position o0\ndcl_psize o1.x\nmov o0, v0\nmov o1, v0.w\n", true);
	Add(programs, "ps_2_x\ndcl v0\ndcl v1\ndcl t0\ndcl t7\nmad r0, v0, v1, t0\nadd r0, r0, -t7\nmov oC0, r0\nmov oC1, v0\n", true);
	// textures of each kind and each way to read them; no single level: the levels have their own tests
	for (const char *kind : {"2d", "cube", "volume"})
	{
		const std::string head = ps + "dcl_" + kind + " s0\ndcl_" + kind + " s7\ndcl_" + kind + " s15\n";
		Add(programs, head + "texld r0, v0, s0\nadd r1, v1, c0\ntexld r1, r1, s7\nmad oC0, r0, c1, r1\n", false);
		Add(programs, head + "texld r0.xyw, v0.yxzw, s15.wzyx\nmov r0.z, c0\ntexldp_sat r1, v1, s7\nadd oC0, r0, r1\n", false);
		Add(programs, head + "mov r0, v0\nmov r0.w, c0.x\ntexldl r0, r0, s0\ntexldb r1, v1, s7\ndsx r2, v0\ndsy r3, v0\n"
			"texldd r2, v0, s15.yxwz, r2, r3\nadd r0, r0, r1\nadd oC0, r0, r2\n", false);
		Add(programs, "vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_" + std::string(kind) + " s2\ndcl_position o0\ndcl_texcoord0 o1\n"
			"mov o0, v0\nmov r0.xyz, v1\nmov r0.w, c0\ntexldl o1, r0, s2.xzyw\n", false);
	}
	const std::string mipped = "ps_3_0\ndcl_texcoord0 v0\ndcl_texcoord1 v1\ndcl_2d s3\n";
	Add(programs, mipped + "texld oC0, v0, s3\n", false, false, true);
	Add(programs, mipped + "def c0, 0.25, 0.25, 0, 0\nmul r0.xyz, v0, c0\nmov r0.w, v1\ntexldb oC0, r0, s3\n", false, false, true);
	Add(programs, mipped + "texldl oC0, v1, s3\n", false, false, true);
	Add(programs, mipped + "dsx r1, v1\ndsy r2, v1\ntexldd oC0, v0, s3, r1, r2\n", false, false, true);
	// a depth texture compares: with z, with z / w, at a level
	const std::string shadow = "ps_3_0\ndcl_texcoord0 v0\ndcl_texcoord1 v1\ndcl_2d s5\ndcl_2d s6\n";
	Add(programs, shadow + "texld r0, v0, s5\ntexld r1, v1, s6\nadd oC0, r0, r1\n", false, false, false, 1 << 5);
	Add(programs, shadow + "add r0, v0, c0_abs.x\ntexldp oC0, r0, s5\n", false, false, false, 1 << 5);
	Add(programs, shadow + "mov r0, v0\nmov r0.w, c0.w\ntexldl r0, r0, s6.zzxy\nadd r1, v1, c1\nmov r1.w, c0.w\ntexldl r1, r1, s6\nadd oC0, r0, r1\n",
		false, false, false, 1 << 6);
}

// ---- generated programs ------------------------------------------------------------------------------------
// Random but legal: arithmetic over a few registers with every modifier, predicates, branches, loops and textures.
struct Generator
{
	bool pixel;
	std::string text;
	u32 depth, loops, budget;

	std::string Swizzle(bool scalar)
	{
		std::string s = ".";
		s += "xyzw"[Random(4)];
		if (!scalar && Random(4))
			for (int i = 0; i < 3; i++)
				s += "xyzw"[Random(4)];
		return s;
	}

	std::string Operand(bool scalar)
	{
		std::string name;
		switch (Random(8))
		{
		case 0: case 1: case 2: name = "r" + std::to_string(Random(5)); break;
		case 3: case 4: name = "v" + std::to_string(Random(3)); break;
		case 5: name = "c" + std::to_string(8 + Random(2)); break;  // def'd
		default: name = "c" + std::to_string(Random(6)); break;
		}
		if (!pixel && !Random(12))
			name = "c[a0." + std::string(1, "xyzw"[Random(4)]) + " + " + std::to_string(Random(6)) + "]";
		const u32 modifier = Random(6);
		return (modifier == 0 || modifier == 1 ? "-" : "") + name + (modifier == 1 || modifier == 2 ? "_abs" : "")
			+ (scalar || Random(3) ? Swizzle(scalar) : "");
	}

	std::string Mask(u32 allowed)
	{
		u32 mask = Random(3) ? Random(16) & allowed : allowed;
		if (!mask)
			mask = allowed;
		std::string s = ".";
		for (u32 i = 0; i < 4; i++)
			if (mask >> i & 1)
				s += "xyzw"[i];
		return s;
	}

	void Arithmetic()
	{
		struct Op { const char *name; u32 sources, scalars, mask; u32 stages; };
		static const Op ops[] = {{"mov", 1, 0, 15, 3}, {"add", 2, 0, 15, 3}, {"sub", 2, 0, 15, 3}, {"mul", 2, 0, 15, 3},
			{"mad", 3, 0, 15, 3}, {"mad", 3, 0, 15, 3}, {"dp3", 2, 0, 15, 3}, {"dp4", 2, 0, 15, 3}, {"min", 2, 0, 15, 3},
			{"max", 2, 0, 15, 3}, {"slt", 2, 0, 15, 1}, {"sge", 2, 0, 15, 1}, {"frc", 1, 0, 15, 3}, {"abs", 1, 0, 15, 3},
			{"lrp", 3, 0, 15, 3}, {"cmp", 3, 0, 15, 2}, {"dp2add", 3, 4, 15, 2}, {"rcp", 1, 1, 15, 3}, {"rsq", 1, 1, 15, 3},
			{"exp", 1, 1, 15, 3}, {"log", 1, 1, 15, 3}, {"pow", 2, 3, 15, 3}, {"nrm", 1, 0, 7, 3}, {"crs", 2, 0, 7, 3},
			{"dst", 2, 0, 15, 1}, {"lit", 1, 0, 15, 1}, {"dsx", 1, 0, 15, 2}, {"dsy", 1, 0, 15, 2}};
		const Op *op;
		do
			op = &ops[Random(sizeof(ops) / sizeof(ops[0]))];
		while (!(op->stages & (pixel ? 2 : 1)));
		std::string predicate;
		if (!Random(6))
			predicate = std::string("(") + (Random(2) ? "!" : "") + "p0" + (Random(2) ? Swizzle(Random(2)) : "") + ") ";
		text += predicate + op->name + (Random(5) ? "" : "_sat") + " r" + std::to_string(Random(5)) + Mask(op->mask);
		for (u32 i = 0; i < op->sources; i++)
			text += ", " + Operand(op->scalars >> i & 1);
		text += "\n";
	}

	void Block(u32 count)
	{
		static const char *const comparisons[] = {"_gt", "_eq", "_ge", "_lt", "_ne", "_le"};
		while (count-- && budget)
		{
			budget--;
			const u32 choice = Random(24);
			if (choice == 0)
				text += std::string("setp") + comparisons[Random(6)] + " p0" + Mask(15) + ", " + Operand(false) + ", " + Operand(false) + "\n";
			else if (choice == 1 && depth < 4)
			{
				depth++;
				const u32 kind = Random(4);
				text += kind == 0 ? std::string("if ") + (Random(2) ? "!" : "") + "b" + std::to_string(Random(16)) + "\n"
					: kind == 1 ? std::string("if ") + (Random(2) ? "!" : "") + "p0" + Swizzle(true) + "\n"
					: std::string("if") + comparisons[Random(6)] + " " + Operand(true) + ", " + Operand(true) + "\n";
				Block(1 + Random(4));
				if (Random(2))
				{
					text += "else\n";
					Block(1 + Random(4));
				}
				text += "endif\n";
				depth--;
			}
			else if (choice == 2 && depth < 4)
			{
				depth++;
				loops++;
				const bool loop = !pixel && Random(2);
				text += loop ? "loop aL, i" + std::to_string(Random(3)) + "\n" : "rep i" + std::to_string(Random(3)) + "\n";
				Block(1 + Random(4));
				if (loop)
					text += "add r" + std::to_string(Random(5)) + ", r0, c[aL + 1]\n";
				if (Random(2))
					text += std::string("break") + comparisons[Random(6)] + " " + Operand(true) + ", " + Operand(true) + "\n";
				Block(1 + Random(2));
				text += loop ? "endloop\n" : "endrep\n";
				loops--;
				depth--;
			}
			else if (choice == 3 && !pixel)
				text += "mova a0" + Mask(15) + ", " + (Random(2) ? "v" : "c") + std::to_string(Random(3)) + Swizzle(false) + "\n";
			else if ((choice == 4 || choice == 5) && pixel)
				text += "texld r" + std::to_string(Random(5)) + Mask(15) + ", " + Operand(false) + ", s" + std::to_string(Random(3)) + "\n";
			else if (choice == 6 && pixel && !Random(3))
				text += "texkill r" + std::to_string(Random(5)) + Mask(15) + "\n";
			else
				Arithmetic();
		}
	}

	std::string Run(bool forPixel)
	{
		pixel = forPixel;
		depth = loops = 0;
		budget = 60;
		text = pixel ? "ps_3_0\ndcl_texcoord0 v0\ndcl_color0 v1\ndcl_texcoord5 v2\ndcl_2d s0\ndcl_cube s1\ndcl_volume s2\n"
			: "vs_3_0\ndcl_position v0\ndcl_normal v1\ndcl_texcoord0 v2\ndcl_position o0\ndcl_texcoord0 o1\ndcl_color0 o2\n";
		text += "def c8, 0, 1, 0.5, -2\ndef c9, 3, 0.125, -1, 10\n";
		for (u32 i = 0; i < 5; i++)
			text += "mov r" + std::to_string(i) + ", " + (i & 1 ? "v" : "c") + std::to_string(i % 3) + "\n";
		Block(12 + Random(14));
		text += pixel ? "add r0, r0, r1\nmad oC0, r2, r3, r0\n" : "mov o0, r0\nadd o1, r1, r2\nmul o2, r3, r4\n";
		return text;
	}
};

// ---- variants and conventions ------------------------------------------------------------------------------
// The alpha test and the sRGB write against their definitions, with an 8-bit and a float target's precision.
static void TestVariants()
{
	const std::vector<u32> tokens = Assemble("ps_3_0\nmov oC0, c0\n");
	Program p = {};
	p.name = "variants";
	p.tokens = tokens;
	if (!Convert(&p))
		return;
	static const float alphas[] = {0, 0.0015f, 0.003f, 0.25f, 0.4999f, 0.5f, 0.50190f, 0.502f, 0.5030f, 0.505f, 0.75f, 1, 1.5f, -1};
	static const u32 refs[] = {0, 1, 128, 255}, maxima[] = {255, 1023, 0};
	std::vector<GfxVkPixelVariant> variants;
	for (u32 func = 0; func < 8; func++)
		for (u32 ref : refs)
			for (u32 max : maxima)
				variants.push_back({func, ref, max, (func + ref) & 1, 0});
	VkCommandBuffer cmd = GfxVk_BeginFrame();
	GfxDevice device;
	device.Begin(cmd);
	const float clear[4] = {KILLED, KILLED, KILLED, KILLED};
	device.ClearColor(&s_color[0], clear);
	GfxVkImage *targets[1] = {&s_color[0]};
	device.SetRenderTargets(1, targets, nullptr);
	device.SetVertexLayout(s_layout);
	const int full[4] = {0, 0, TARGET, TARGET};
	device.SetScissor(full);
	device.SetRenderStates(s_blend, s_depthOff, s_raster, 0);
	device.SetShader(GFXVK_VS, s_passVs);
	device.SetShader(GFXVK_PS, p.object);
	const u32 count = sizeof(alphas) / 4;
	const auto color = [](u32 i, float *out) {
		out[0] = (float)i / 13;
		out[1] = 0.002f + 0.0003f * (float)i;
		out[2] = i & 1 ? -0.5f : 1.25f;
	};
	for (u32 v = 0; v < variants.size(); v++)
	{
		device.SetPixelVariant(&variants[v]);
		for (u32 i = 0; i < count; i++)
		{
			Case c = {};
			c.program = &p;
			color(i, c.c[0]);
			c.c[0][3] = alphas[i];
			c.x = i * 4;
			c.y = v * 2;
			// two rows of pixels per variant: the next one's triangle covers the rest, so clip to them
			const int rows[4] = {0, (int)v * 2, TARGET, 2};
			device.SetScissor(rows);
			CHECK(DrawCase(&device, &c), "variant draw: %s", gfxVk.error);
		}
	}
	device.CopyImageToBuffer(&s_color[0], &s_readback[0]);
	device.End();
	CHECK(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);
	vk.DeviceWaitIdle(gfxVk.device);
	u32 passed = 0;
	for (u32 v = 0; v < variants.size(); v++)
	{
		const GfxVkPixelVariant &s = variants[v];
		for (u32 i = 0; i < count; i++)
		{
			double a = alphas[i], ref = s.alphaRef / 255.0;
			if (s.alphaMax)
			{
				a = nearbyint(fmin(fmax(a, 0), 1) * s.alphaMax);
				ref = (double)s.alphaRef * s.alphaMax / 255;
			}
			const bool passes[8] = {false, a < ref, a == ref, a <= ref, a > ref, a != ref, a >= ref, true};
			const float *got = (const float *)s_readback[0].allocation.mapped + (v * 2 * TARGET + i * 4) * 4;
			const bool drawn = got[0] != KILLED;
			passed += drawn;
			if (drawn != passes[s.alphaFunc])
			{
				Fail("alpha test: func %u ref %u max %u alpha %g: %s", s.alphaFunc, s.alphaRef, s.alphaMax, alphas[i],
					drawn ? "drawn" : "killed");
				continue;
			}
			if (!drawn)
				continue;
			float expected[4];
			color(i, expected);
			expected[3] = alphas[i];
			for (u32 k = 0; k < 3 && s.srgbWrite; k++)
			{
				const double x = fmin(fmax((double)expected[k], 0), 1);
				expected[k] = (float)(x <= 0.0031308 ? x * 12.92 : 1.055 * pow(x, 1 / 2.4) - 0.055);
			}
			// an 8-bit target's step is 0.004: the curve's error is far below it
			for (u32 k = 0; k < 4; k++)
				CHECK(fabsf(got[k] - expected[k]) <= (s.srgbWrite && k < 3 ? 2e-6f : 0), "sRGB %u: %g, expected %g", s.srgbWrite,
					got[k], expected[k]);
		}
	}
	printf("variants: %zu combinations of alpha test and sRGB write, %zu pixels, %u drawn\n", variants.size(),
		variants.size() * count, passed);
	GfxVkPipelines_Shutdown();
	GfxVkShader_Destroy(p.object);
	GfxVkSm3_Free(&p.shader);
}

// Direct3D 9's pixel centres (GfxDevice::SetPixelCenters): a rectangle at fractional coordinates covers the pixels
// whose whole-numbered centres it holds, its top and left edges included, and its texture coordinates are sampled
// there. And an unbound texture of each kind reads zero.
static void TestConventions()
{
	Program p = {};
	p.name = "conventions";
	p.tokens = Assemble("ps_3_0\ndcl_texcoord0 v0\ndcl vPos.xy\ndcl_2d s0\ndcl_cube s1\ndcl_volume s2\nmov r1, c0.x\ntexldl r2, r1, s0\n"
		"texldl r3, r1, s1\nadd r2, r2, r3\ntexldl r3, r1, s2\nadd r2, r2, r3\nadd r0.xy, v0, r2\nmov r0.zw, vPos.xyxy\nmov oC0, r0\n");
	if (!Convert(&p))
		return;
	static const float rectangles[][4] = {{10, 5, 20, 9}, {30.4f, 5.6f, 40.5f, 9.4f}, {50.5f, 5.5f, 60, 9}, {0, 20, 4, 30}};
	for (u32 whole = 0; whole < 2; whole++)
	{
		VkCommandBuffer cmd = GfxVk_BeginFrame();
		GfxDevice device;
		device.Begin(cmd);
		const float clear[4] = {KILLED, KILLED, KILLED, KILLED};
		device.ClearColor(&s_color[0], clear);
		GfxVkImage *targets[1] = {&s_color[0]};
		device.SetRenderTargets(1, targets, nullptr);
		device.SetVertexLayout(s_layout);
		const int full[4] = {0, 0, TARGET, TARGET};
		device.SetScissor(full);
		device.SetPixelCenters(whole);
		device.SetViewport(full, 0, 1);
		device.SetRenderStates(s_blend, s_depthOff, s_raster, 0);
		device.SetShader(GFXVK_VS, s_passVs);
		device.SetShader(GFXVK_PS, p.object);
		const float constants[4] = {0.5f, 0, 0, 0};
		device.UploadStageConstants(GFXVK_PS, 0, constants, 16);
		device.SetTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP);
		for (const float *r : rectangles)
		{
			GfxVkUpload upload;
			CHECK(GfxVkUpload_Alloc(4 * 256, 16, &upload), "vertices: %s", gfxVk.error);
			float (*out)[16][4] = (float (*)[16][4])upload.data;
			memset(out, 0, 4 * 256);
			for (u32 v = 0; v < 4; v++)
			{
				const float x = r[v & 1 ? 2 : 0], y = r[v & 2 ? 3 : 1];
				out[v][0][0] = x / TARGET * 2 - 1;
				out[v][0][1] = 1 - y / TARGET * 2;
				out[v][0][2] = 0.5f;
				out[v][0][3] = 1;
				out[v][5][0] = x;
				out[v][5][1] = y;
			}
			device.SetVertexBuffer(0, upload.buffer, upload.offset, 256);
			CHECK(device.Draw(4, 1, 0, 0), "draw: %s", gfxVk.error);
		}
		device.CopyImageToBuffer(&s_color[0], &s_readback[0]);
		device.End();
		CHECK(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);
		vk.DeviceWaitIdle(gfxVk.device);
		u32 covered = 0;
		for (u32 y = 0; y < 64; y++)
		{
			for (u32 x = 0; x < 64; x++)
			{
				const float cx = (float)x + (whole ? 0 : 0.5f), cy = (float)y + (whole ? 0 : 0.5f);
				bool inside = false;
				for (const float *r : rectangles)
					inside |= cx >= r[0] && cx < r[2] && cy >= r[1] && cy < r[3];
				const float *got = (const float *)s_readback[0].allocation.mapped + (y * TARGET + x) * 4;
				CHECK((got[0] != KILLED) == inside, "centres %s: pixel (%u, %u) is %s", whole ? "whole" : "at .5", x, y,
					inside ? "missing" : "drawn");
				if (!inside || got[0] == KILLED)
					continue;
				covered++;
				CHECK(fabsf(got[0] - cx) < 1e-4f && fabsf(got[1] - cy) < 1e-4f && got[2] == (float)x && got[3] == (float)y,
					"centres %s: pixel (%u, %u) has (%g, %g), vPos (%g, %g)", whole ? "whole" : "at .5", x, y, got[0], got[1],
					got[2], got[3]);
			}
		}
		printf("pixel centres %s: %u pixels covered as expected\n", whole ? "at whole coordinates" : "at .5", covered);
	}
	GfxVkPipelines_Shutdown();
	GfxVkShader_Destroy(p.object);
	GfxVkSm3_Free(&p.shader);
}

// What the back end learns from a conversion.
static void TestReflection()
{
	GfxVkSm3Shader s;
	std::vector<u32> t = Assemble("vs_3_0\ndcl_position v0\ndcl_texcoord2 v1.xy\ndcl_position o0\ndcl_color0 o1.xyz\ndcl_psize o2.x\n"
		"def c4, 1,1,1,1\nmov o0, v0\nadd o1, c4, c9\nm3x3 r0.xyz, v0, c40\nif b3\nrep i2\nmov o2, v1.x\nendrep\nendif\n");
	CHECK(GfxVkSm3_Convert(t.data(), (u32)t.size(), &s_options, &s), "reflection: %s", s.error);
	CHECK(s.stage == GFXVK_VS && s.major == 3 && !s.minor, "version");
	CHECK(s.floatConstantCount == 43 && s.floatConstants[0] == 1 << 9 && s.floatConstants[1] == 7 << 8 && !s.floatConstantsRelative,
		"float constants: %u %x %x", s.floatConstantCount, s.floatConstants[0], s.floatConstants[1]);
	CHECK(s.intConstants == 1 << 2 && s.boolConstants == 1 << 3, "integer and boolean constants");
	CHECK(s.inputCount == 2 && s.inputs[1].usage == 5 && s.inputs[1].usageIndex == 2 && s.inputs[1].mask == 3
		&& s.inputs[1].location == GfxVkSm3_AttributeLocation(5, 2), "inputs");
	CHECK(s.outputCount == 3 && s.outputs[1].usage == 10 && s.outputs[1].mask == 7 && s.outputs[1].location == 8 && s.writesPointSize,
		"outputs");
	CHECK(s.bindingCount == 2 && s.bindings[0].binding == 0 && s.bindings[1].binding == 1, "bindings");
	GfxVkSm3_Free(&s);
	t = Assemble("ps_3_0\ndcl_texcoord1 v0\ndcl vFace\ndcl_cube s3\ndcl_2d s4\ntexld r0, v0, s3\ntexkill r0\nmov oC0, r0\nmov oC2, vFace\n"
		"mov oDepth, r0.x\n");
	CHECK(GfxVkSm3_Convert(t.data(), (u32)t.size(), &s_options, &s), "reflection: %s", s.error);
	CHECK(s.samplers == 1 << 3 && s.samplerTypes[3] == VK_IMAGE_VIEW_TYPE_CUBE && s.colorOutputs == 5 && s.kills && s.writesDepth
		&& s.readsFace && !s.readsPosition && !s.floatConstantCount, "pixel shader reflection");
	CHECK(s.bindingCount == 2 && !s.depthSamplers && s.bindings[0].binding == 19 && s.bindings[1].binding == 35
		&& s.bindings[1].viewType == VK_IMAGE_VIEW_TYPE_CUBE, "pixel shader bindings");
	GfxVkSm3_Free(&s);
	t = Assemble("vs_3_0\ndcl_position v0\ndcl_position o0\nmova a0.x, v0.x\nmov o0, c[a0.x]\n");
	CHECK(GfxVkSm3_Convert(t.data(), (u32)t.size(), &s_options, &s), "reflection: %s", s.error);
	CHECK(s.floatConstantsRelative && s.floatConstantCount == 256, "relative constants");
	GfxVkSm3_Free(&s);
}

static void Unit()
{
	TestReflection();
	std::vector<Program> programs;
	AddArithmetic(&programs);
	AddFeatures(&programs);
	RunPrograms(&programs, 24);
	PrintTotals("hand-written programs");
	s_totals = {};
	programs.clear();
	for (u32 i = 0; i < 600; i++)
	{
		Generator generator;
		Add(&programs, generator.Run(i & 1), false, false);
	}
	RunPrograms(&programs, 12);
	PrintTotals("generated programs");
	TestVariants();
	TestConventions();
}

// ---- the game's shaders ------------------------------------------------------------------------------------
static const char *OpcodeName(u32 opcode)
{
	static const struct { u32 opcode; const char *name; } names[] = {{0, "nop"}, {1, "mov"}, {2, "add"}, {3, "sub"},
		{4, "mad"}, {5, "mul"}, {6, "rcp"}, {7, "rsq"}, {8, "dp3"}, {9, "dp4"}, {10, "min"}, {11, "max"}, {12, "slt"},
		{13, "sge"}, {14, "exp"}, {15, "log"}, {18, "lrp"}, {19, "frc"}, {32, "pow"}, {35, "abs"}, {36, "nrm"},
		{37, "sincos"}, {38, "rep"}, {39, "endrep"}, {41, "ifc"}, {42, "else"}, {43, "endif"}, {65, "texkill"},
		{66, "texld"}, {88, "cmp"}, {90, "dp2add"}, {91, "dsx"}, {92, "dsy"}, {93, "texldd"}, {95, "texldl"},
		{0x10000 + 66, "texldp"}, {0x20000 + 66, "texldb"}, {31, "dcl"}, {48, "defi"}, {81, "def"}};
	for (const auto &n : names)
		if (n.opcode == opcode)
			return n.name;
	return "?";
}

// The samplers whose names in the program's constant table (CTAB) say they hold shadow maps: the game binds a depth
// texture there, so reading it compares.
static u32 ShadowSamplers(const std::vector<u32> &tokens)
{
	for (u32 at = 1; at + 2 < tokens.size() && (tokens[at] & 0xFFFF) == 0xFFFE; at += 1 + (tokens[at] >> 16 & 0x7FFF))
	{
		if (tokens[at + 1] != 0x42415443)  // "CTAB"
			continue;
		const u32 bytes = ((tokens[at] >> 16 & 0x7FFF) - 1) * 4;
		const char *const table = (const char *)&tokens[at + 2];
		u32 header[5], found = 0;
		memcpy(header, table, sizeof(header));
		for (u32 i = 0; i < header[3]; i++)
		{
			u32 name;
			u16 set, index;
			const u32 entry = header[4] + i * 20;
			if (entry + 20 > bytes)
				break;
			memcpy(&name, table + entry, 4);
			memcpy(&set, table + entry + 4, 2);
			memcpy(&index, table + entry + 6, 2);
			if (set == 3 && index < 16 && name + 9 < bytes && !strncmp(table + name, "shadowmap", 9))
				found |= 1u << index;
		}
		return found;
	}
	return 0;
}

static void Zone(const char *path)
{
	FILE *f = fopen(path, "rb");
	if (!f)
	{
		Fail("%s: can't be opened", path);
		return;
	}
	std::vector<Program> programs;
	u32 header[2], used[2] = {}, longest = 0;
	u32 opcodes[2][0x300] = {};
	while (fread(header, 4, 2, f) == 2)
	{
		Program p = {};
		p.tokens.resize(header[0] / 4);
		if (fread(p.tokens.data(), 1, header[0], f) != header[0])
			break;
		const bool pixel = p.tokens[0] >> 16 == 0xFFFF;
		p.name = (pixel ? "ps " : "vs ") + std::to_string(programs.size());
		p.depthSlots = pixel ? ShadowSamplers(p.tokens) : 0;
		p.smallInputs = false;
		bool seen[0x300] = {};
		u32 instructions = 0;
		for (u32 at = 1; p.tokens[at] != 0xFFFF;)
		{
			const u32 token = p.tokens[at], op = token & 0xFFFF;
			if (op == 0xFFFE)
			{
				at += 1 + (token >> 16 & 0x7FFF);
				continue;
			}
			seen[(op & 0xFF) + (op == 66 ? (token >> 16 & 3) * 0x100 : 0)] = true;
			instructions += op != 31 && op != 48 && op != 81;
			at += 1 + (token >> 24 & 0xF);
		}
		for (u32 i = 0; i < 0x300; i++)
			opcodes[pixel][i] += seen[i];
		longest = instructions > longest ? instructions : longest;
		used[pixel]++;
		programs.push_back(p);
	}
	fclose(f);
	printf("%zu programs: %u vertex, %u pixel, up to %u instructions\n", programs.size(), used[0], used[1], longest);
	for (u32 pixel = 0; pixel < 2; pixel++)
	{
		printf("%s:", pixel ? "ps, programs using" : "vs, programs using");
		for (u32 i = 0; i < 0x300; i++)
			if (opcodes[pixel][i])
				printf(" %s %u", OpcodeName((i & 0xFF) | (i >> 8) << 16), opcodes[pixel][i]);
		printf("\n");
	}
	u32 shadows = 0;
	for (const Program &p : programs)
		shadows += p.depthSlots != 0;
	printf("%u read a shadow map\n", shadows);
	RunPrograms(&programs, 8);
	PrintTotals("the game's shaders");
	s_totals = {};
	s_fast = true;
	s_options.precise = false;
	RunPrograms(&programs, 8);
	PrintTotals("the game's shaders, arithmetic left to the driver");
}

// ---- malformed programs ------------------------------------------------------------------------------------
// The tokens against the end of a page with nothing after it (and nothing before the page): reading outside them is
// a crash.
struct GuardedTokens
{
	enum { BYTES = 1 << 16 };
	u8 *base;
	size_t page;

	GuardedTokens()
	{
		page = (size_t)sysconf(_SC_PAGESIZE);
		base = (u8 *)mmap(nullptr, BYTES + 2 * page, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
		mprotect(base + page, BYTES, PROT_READ | PROT_WRITE);
	}

	const u32 *Place(const std::vector<u32> &tokens)
	{
		u32 *at = (u32 *)(base + page + BYTES) - tokens.size();
		if (!tokens.empty())
			memcpy(at, tokens.data(), tokens.size() * 4);
		return at;
	}
};

static void Malformed()
{
	GuardedTokens guarded;
	static const struct { const char *text, *reason; } wrong[] = {
		{"ps_1_4\nmov r0, c0", "version"}, {"ps_3_0\nmov r40, c0\n", "past the last"}, {"ps_3_0\nmov r0, c224\n", "past the last"},
		{"ps_3_0\nmov r0, v0\nmov oC0, r0\n", "isn't declared"}, {"ps_3_0\nslt r0, c0, c1\n", "doesn't have"},
		{"vs_3_0\ntexld r0, c0, s0\n", "doesn't have"}, {"ps_3_0\nmov c0, c1\n", "can't be written"},
		{"ps_3_0\nmov r0, oC0\n", "wrong register type"}, {"ps_3_0\ntexld r0, c0, c1\n", "wrong register type"},
		{"ps_3_0\ntexld r0, c0, s0\n", "isn't declared"}, {"ps_3_0\nmov r0, c[a0.x]\n", "doesn't have"},
		{"ps_3_0\nrcp r0, c0\n", "replicate"}, {"ps_3_0\nendif\n", "without if"}, {"ps_3_0\nelse\n", "without if"},
		{"ps_3_0\nif b0\nmov r0, c0\n", "isn't closed"}, {"ps_3_0\nif b0\nelse\nelse\nendif\n", "without if"},
		{"ps_3_0\nrep i0\nendloop\n", "isn't open"}, {"ps_3_0\nbreak\n", "outside a loop"}, {"ps_3_0\ncall l0\n", "doesn't exist"},
		{"ps_3_0\nret\nlabel l0\ncall l0\nret\n", "not after the call"}, {"ps_3_0\nret\nlabel l0\nmov r0, c0\n", "without a ret"},
		{"ps_3_0\nlabel l0\nret\n", "follow a ret"}, {"ps_3_0\nret\nmov r0, c0\n", "after a ret"},
		{"ps_3_0\nrep i0\nret\nendrep\n", "inside flow"}, {"ps_3_0\nmad r0, c0, c1\n", "shorter"},
		{"ps_3_0\nadd r0, c0, c1, c2\n", "longer"}, {"ps_3_0\ndcl_position0 v0\n", "no location"},
		{"vs_3_0\ndcl_texcoord9 v0\n", "no location"},
		{"ps_3_0\ndcl_texcoord8 v0\n", "no location"}, {"ps_3_0\ndcl_texcoord0 v0.xy\ndcl_texcoord1 v0.yz\n", "same component"},
		{"vs_3_0\nmov o3, c0\n", "isn't declared"}, {"vs_3_0\nmova r0, c0\n", "only a0"}, {"vs_3_0\nmov a0, c0\n", "can't be written"},
		{"vs_3_0\nm4x4 r0, v0, c254\n", "past the last"}, {"ps_3_0\nmov r0, c0\nif aL\nendif\n", "wrong register type"},
		{"ps_2_0\ntexldl r0, c0, s0\n", "doesn't have"}, {"ps_3_0\n(p0) if b0\nendif\n", ""},
	};
	u32 rejected = 0;
	for (const auto &w : wrong)
	{
		const std::vector<u32> tokens = Assemble(w.text);
		GfxVkSm3Shader s;
		const bool ok = GfxVkSm3_Convert(guarded.Place(tokens), (u32)tokens.size(), nullptr, &s);
		CHECK(!ok && !s.spirv && !strncmp(s.error, "token ", 6) && strstr(s.error, w.reason), "%s: %s, expected \"%s\"", w.text,
			ok ? "converted" : s.error, w.reason);
		rejected += !ok;
		GfxVkSm3_Free(&s);
	}
	printf("%u wrong programs rejected, each with its reason\n", rejected);

	// damaged ones: cut short, words changed, words swapped, noise after a good version token
	std::vector<Program> programs;
	AddFeatures(&programs);
	u32 accepted = 0, refused = 0, kept = 0;
	for (u32 round = 0; round < 60000; round++)
	{
		std::vector<u32> tokens = programs[Random((u32)programs.size())].tokens;
		const u32 kind = Random(8);
		if (kind == 0)
			tokens.resize(Random((u32)tokens.size()));
		else if (kind == 1)
		{
			for (u32 i = 1; i < tokens.size(); i++)
				tokens[i] = Random();
		}
		else
		{
			for (u32 n = 1 + Random(3); n--;)
			{
				u32 *const token = &tokens[Random((u32)tokens.size())];
				switch (Random(4))
				{
				case 0: *token ^= 1u << Random(32); break;
				case 1: *token = Random(); break;
				case 2: *token = tokens[Random((u32)tokens.size())]; break;
				default: *token = (*token & ~0xFFu) | Random(97); break;
				}
			}
		}
		GfxVkSm3Shader s;
		if (GfxVkSm3_Convert(guarded.Place(tokens), (u32)tokens.size(), &s_options, &s))
		{
			accepted++;
			if (kept < 1500)  // spirv-val checks these
			{
				WriteSpirv(&s);
				kept++;
			}
		}
		else
		{
			refused++;
			CHECK(!strncmp(s.error, "token ", 6) && strlen(s.error) > 10, "rejected without a reason: \"%s\"", s.error);
		}
		GfxVkSm3_Free(&s);
	}
	printf("%u damaged programs rejected, %u still legal and converted, no read outside the tokens\n", refused, accepted);
}

int main(int argc, char **argv)
{
	setvbuf(stdout, nullptr, _IOLBF, 0);  // what is done so far shows when it is stopped
	const std::string mode = argc > 1 ? argv[1] : "";
	const int folder = mode == "zone" ? 3 : 2;
	s_folder = argc > folder ? argv[folder] : nullptr;
	if (mode == "malformed")
		Malformed();
	else if (!StartDevice())
		return 1;
	else if (mode == "unit")
		Unit();
	else if (mode == "zone" && argc > 2)
		Zone(argv[2]);
	else
		Fail("usage: test_shaders unit|zone <file>|malformed [spirv folder]");
	if (gfxVk.device)
		vk.DeviceWaitIdle(gfxVk.device);
	printf("%s: %s\n", mode.c_str(), s_failures ? "FAILED" : "ok");
	return s_failures ? 1 : 0;
}
