// gfx_vk/d3d9_state.h: the engine's Direct3D 9 state as Vulkan's (docs/vulkan.md, stage 3).
//
// The renderer keeps what it last gave Direct3D as two state words per draw, one word per sampler, Direct3D's own
// format numbers and vertex declarations. These turn each into the object GfxDevice takes. They describe, they don't
// remember: the engine's caches (GfxCmdBufState) stay the only record of what is in force.
#pragma once

#include "gfx_device.h"

struct D3DVERTEXELEMENT9;

// ---- formats -----------------------------------------------------------------------------------------------
struct GfxVkD3d9Format
{
	VkFormat format;
	VkFormat srgbFormat;           // what a texture with sRGB reads is viewed as; UNDEFINED: the format has no such form
	VkComponentMapping components; // where the components a shader reads come from (luminance, alpha only, no alpha)
	u32 blockSize, blockBytes;     // 4 texels a side for DXT, else 1
	bool depth;
	float depthSteps;              // a depth format's steps from 0 to 1, for GfxVkD3d9RenderState::depthSteps
	bool noAlpha;                  // X8R8G8B8: as a render target its alpha reads as 1 whatever was written
	u32 alphaMax;                  // GfxVkPixelVariant's
};

// False for a format the engine doesn't use (docs/vulkan.md lists those it does).
bool GfxVkD3d9_Format(u32 d3dFormat, GfxVkD3d9Format *out);

// ---- render states -----------------------------------------------------------------------------------------
// The state words (GfxVkD3d9_ReadStateBits gives them), with what they don't hold: the depth bias (polygon offset settings, shadow maps) and the colour target's format.
struct GfxVkD3d9RenderState
{
	u32 stateBits[2];
	float depthBias;               // D3DRS_DEPTHBIAS: added to a depth of 0 to 1
	float slopeScaledDepthBias;    // D3DRS_SLOPESCALEDEPTHBIAS
	u32 targetAlphaMax;            // the colour target's GfxVkD3d9Format::alphaMax and noAlpha
	u32 targetNoAlpha;
	float depthSteps;              // the depth target's GfxVkD3d9Format::depthSteps
	u32 srgbInShader;              // D3DRS_SRGBWRITEENABLE is made by the pixel shader (GfxVkPixelVariant::srgbWrite):
	                               // the target isn't viewed through an sRGB format
};

struct GfxVkD3d9States
{
	const GfxVkBlendState *blend;
	const GfxVkDepthStencilState *depthStencil;
	const GfxVkRasterizerState *rasterizer;
	GfxVkPixelVariant pixelVariant;
};

// The two words in force, from GfxCmdBufState's: activeStateBits and the first of refStateBits. The active words keep the
// fields of what is switched off as they last were, and only the reference word still says that blending is off. Those
// fields come out 0, so words that draw alike are alike.
void GfxVkD3d9_ReadStateBits(const u32 activeStateBits[2], u32 refStateBits0, u32 stateBits[2]);

// Whether a draw's sRGB writes have to go through the target's sRGB form (GfxDevice::SetSrgbWrite): when it blends, as
// the target's colour is then converted too. Any other is converted in its shader (srgbInShader), which leaves the render
// pass alone.
bool GfxVkD3d9_SrgbThroughTarget(u32 stateBits0);

// The states' descriptions (their ids 0).
void GfxVkD3d9_Describe(const GfxVkD3d9RenderState *state, GfxVkBlendState *blend, GfxVkDepthStencilState *depthStencil,
	GfxVkRasterizerState *rasterizer, GfxVkPixelVariant *variant);
// The state objects, made the first time a combination is asked for. The render thread's alone. Null when out of memory
// or of room (GfxVk_SetError).
const GfxVkD3d9States *GfxVkD3d9_States(const GfxVkD3d9RenderState *state);

// The blend state object of a description (its id ignored): the same one a draw with it gets. From any thread.
const GfxVkBlendState *GfxVkD3d9_Blend(const GfxVkBlendState *description);

// ---- samplers ----------------------------------------------------------------------------------------------
// A decoded sampler state word (GfxCmdBufState::decodedSamplerState) with the global mip bias (dx.mipBias); depthCompare
// when the texture has a depth format. The word's sRGB bit is the texture's view, not the sampler.
void GfxVkD3d9_DescribeSampler(u32 decoded, float mipBias, bool depthCompare, VkSamplerCreateInfo *out);
VkSampler GfxVkD3d9_Sampler(u32 decoded, float mipBias, bool depthCompare);

// ---- vertices ----------------------------------------------------------------------------------------------
// A vertex declaration's elements, up to D3DDECL_END. False for an element type the engine doesn't use, or a semantic
// with no attribute location.
bool GfxVkD3d9_VertexLayout(const D3DVERTEXELEMENT9 *elements, GfxVkVertexLayout *out);

void GfxVkD3d9_Shutdown();  // the samplers and state objects made here
