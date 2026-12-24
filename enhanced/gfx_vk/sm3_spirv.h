// gfx_vk/sm3_spirv.h: Direct3D 9 shader bytecode (shader models 2 and 3) converted to SPIR-V for Vulkan 1.3.
//
// The fast files carry the renderer's shaders as Direct3D 9 bytecode (docs/shaders.md has what they use). This turns
// one program's tokens into one SPIR-V module with the entry point "main", plus what the back end needs to know to
// draw with it. The module is laid out for gfx_device.h:
//
//   descriptor set    the stage's GfxVkStage (0 vertex, 1 pixel)
//   binding 0 (b0)    the float constant registers: vec4 c[floatConstantCount], a uniform buffer
//   binding 1 (b1)    GfxVkSm3IntBlock, only in a shader that reads integer or boolean constants from the device
//   binding 16 + n    sampler s<n>
//   binding 32 + n    the texture bound to s<n>
//   binding 48 + n    the same when it has a depth format (2D samplers of pixel shaders): GFXVK_BINDING_DEPTH
//   vertex inputs     a location per semantic: GfxVkSm3_AttributeLocation
//   varyings          a location per semantic: GfxVkSm3_VaryingLocation. A vertex shader writes all of them (zero where
//                     the original writes none), so any vertex shader goes with any pixel shader, as in Direct3D 9.
//   pixel outputs     oC<n> at location n
//
// Render states that Direct3D 9 applies after or inside the pixel shader and Vulkan does not have are specialization
// constants (GfxVkSm3SpecConstant), so each is folded away when its pipeline is built; GfxDevice::SetPixelVariant sets
// them.
//
// Conventions the module relies on: the viewport is flipped (GfxDevice::SetViewport), so positions are written as they
// come, clip-space y up and depth 0 to 1; and Direct3D 9's pixel centres at whole coordinates come from the viewport
// too (GfxDevice::SetPixelCenters), not from the shader.
#pragma once

#include "gfx_device.h"

enum
{
	GFXVK_SM3_FLOAT_CONSTANTS = 256,  // c0-c255 (a pixel shader has c0-c223)
	// locations a vertex shader writes: with the built-ins, the 64 components every Vulkan driver has
	GFXVK_SM3_VARYINGS = 14,
	GFXVK_SM3_MAX_IO = 32,
};

// Specialization constant ids (GfxVkPixelVariant has what each means).
enum GfxVkSm3SpecConstant
{
	GFXVK_SM3_SPEC_ALPHA_FUNC,
	GFXVK_SM3_SPEC_ALPHA_REF,
	GFXVK_SM3_SPEC_ALPHA_MAX,
	GFXVK_SM3_SPEC_SRGB_WRITE,
	GFXVK_SM3_SPEC_DEPTH_TEXTURES,
	GFXVK_SM3_SPEC_WIDE,
	GFXVK_SM3_SPEC_COUNT,
};

// b1: SetVertexShaderConstantI/B and SetPixelShaderConstantI/B.
struct GfxVkSm3IntBlock
{
	int i[16][4];
	u32 b;          // bit n: b<n>
	u32 unused[3];
};

// A vertex input, a varying: a semantic (D3DDECLUSAGE and its index), the components declared, and the location.
struct GfxVkSm3Semantic
{
	u8 usage, usageIndex;
	u8 mask;        // bit 0: x
	u8 location;    // 0xFF: a built-in (position, point size)
};

struct GfxVkSm3Options
{
	// Direct3D 9 hardware multiplies zero by anything, infinities and NaN included, to zero, and shaders rely on it
	// (a normalize of the zero vector). true drops that and uses the plain product, which costs less where the driver
	// doesn't know the pattern.
	bool plainMultiply;
	// Arithmetic exactly as written (NoContraction). Without it a driver may fuse, regroup and cancel (x - x is 0 even
	// where x is infinite), as Direct3D 9 drivers did: faster, and off by rounding. The tests compare with it on.
	bool precise;
	// Asks the driver to keep infinities, NaN and the sign of zero (SignedZeroInfNanPreserve). Only where
	// shaderSignedZeroInfNanPreserveFloat32 is set: gfxVk.preserveInfNan.
	bool preserveInfNan;
	// Asks for denormal floats to be flushed to zero, as Direct3D 9 hardware does (DenormFlushToZero). Only where
	// shaderDenormFlushToZeroFloat32 is set: gfxVk.flushDenormals.
	bool flushDenormals;
	// oC0 goes to location 1 too, when GfxVkPixelVariant::wide asks for it (GfxVkShader_KeepForWide).
	bool wideOutput;
	// bit n: s<n> never has a texture of a depth format, so the comparison Direct3D 9 makes with one is left out, and
	// its descriptor.
	u32 neverDepth;
	// Vertex shaders: over 1, b0 holds this many copies of c[], constantStride registers apart (at least floatConstantCount),
	// and an instance reads the copy of its number (gl_InstanceIndex): one draw for models that differ in their constants.
	// The buffer bound may be shorter, down to the instances drawn.
	u32 constantCopies, constantStride;
};

struct GfxVkSm3Shader
{
	u32 *spirv;
	u32 wordCount;
	GfxVkStage stage;
	u8 major, minor;                    // 3.0; 2.1 is ps_2_x or vs_2_x

	// Constants read from the device (not those the shader defines itself with def, defi and defb).
	u32 floatConstantCount;             // registers b0 must hold, from c0
	u32 floatConstants[GFXVK_SM3_FLOAT_CONSTANTS / 32];  // bit n: c<n> is read by name
	bool floatConstantsRelative;        // read through a0 or aL too: any register may be, and the count is all of them
	u16 intConstants, boolConstants;    // bit n: i<n>, b<n>

	u16 samplers;                       // bit n: s<n> is sampled
	u16 depthSamplers;                  // bit n: and has binding 48 + n
	VkImageViewType samplerTypes[GFXVK_SAMPLER_SLOTS];  // 2D, cube or 3D, for the bits set in samplers

	u32 inputCount, outputCount;
	GfxVkSm3Semantic inputs[GFXVK_SM3_MAX_IO];   // vertex: attributes; pixel: varyings read
	GfxVkSm3Semantic outputs[GFXVK_SM3_MAX_IO];  // vertex: what it writes, position included; pixel: empty

	u8 colorOutputs;                    // pixel: bit n: writes oC<n>
	bool kills, writesDepth;            // pixel: has texkill (not counting the alpha test), writes oDepth
	bool readsPosition, readsFace;      // pixel: vPos, vFace
	bool writesPointSize;               // vertex

	u32 bindingCount;
	GfxVkShaderBinding bindings[2 + 3 * GFXVK_SAMPLER_SLOTS];

	char error[128];                    // why the conversion failed: "token 12: ..."
};

// Converts a program. Nothing outside tokens[0..tokenCount) is read, whatever the tokens say; on malformed or
// unsupported bytecode it returns false with the reason in out->error. Tokens after the end token are ignored.
bool GfxVkSm3_Convert(const u32 *tokens, u32 tokenCount, const GfxVkSm3Options *options, GfxVkSm3Shader *out);
void GfxVkSm3_Free(GfxVkSm3Shader *shader);  // the SPIR-V; safe after a failed conversion

// The vertex attribute location of a vertex declaration element's semantic (D3DVERTEXELEMENT9 Usage, UsageIndex), and
// the location a semantic is passed from the vertex to the pixel shader at; 0xFF when it has none.
u8 GfxVkSm3_AttributeLocation(u32 usage, u32 usageIndex);
u8 GfxVkSm3_VaryingLocation(u32 usage, u32 usageIndex);

// The shader object for a converted program (vk_pipeline.cpp).
GfxVkShader *GfxVkShader_CreateSm3(const GfxVkSm3Shader *shader);
// For a pixel shader with one colour that may draw to a target with a second image (gfx_wide.h): keeps the program, to be
// converted once more with wideOutput when the first such pipeline is made. The shader's own module doesn't write to an
// output most pipelines haven't got. options as it was converted with. False: out of memory.
bool GfxVkShader_KeepForWide(GfxVkShader *shader, const u32 *tokens, u32 tokenCount, const GfxVkSm3Options *options);
