// gfx_vk/gfx_copy.h: copies Vulkan has no command for, drawn: into an image of several samples, of an image whose shaders
// see other components than it holds (X8R8G8B8's alpha is 1), into one that can only be drawn to, or through a gamma ramp.
#pragma once

#include "gfx_device.h"

struct GfxVkCopy
{
	GfxVkImage *from;              // of one sample, that shaders can read; as they see it (textureView)
	VkRect2D fromRect;
	GfxVkImage *to;                // a colour target
	VkRect2D toRect;
	bool linear;                   // scaled with a linear filter instead of the nearest texel
	GfxVkImage *ramp;              // 256 x 1: what each 8-bit red, green and blue becomes (in its own component); or null
};
// The copy with the commands there are for it where they do, resolving several samples first, and drawn otherwise. `drawn`
// asks for that: for what shaders see of `from` rather than what it holds. `device` records in `cmd` and goes on after.
// False, with nothing recorded, when a rectangle is empty or reaches outside its image, or the images don't allow it.
bool GfxVkCopy_Rect(GfxDevice *device, VkCommandBuffer cmd, const GfxVkCopy *copy, bool drawn);
// Records the copy as a draw, outside a render pass. Whoever records in the same command buffer has its bindings to give again
// (GfxDevice::Continue).
bool GfxVkCopy_Draw(VkCommandBuffer cmd, const GfxVkCopy *copy);
void GfxVkCopy_Shutdown();

// A rectangle drawn over by a pixel shader of the renderer's own (GfxVkShader_FromSm3): v0.xy is where it is in `fromRect` of
// the first texture, s0 and s1 are the textures, each as wide as its image is.
struct GfxVkPass
{
	GfxVkImage *to;
	VkRect2D toRect, fromRect;
	const GfxVkShader *shader;
	GfxVkImage *textures[2];
	bool linear;                   // the first with a linear filter; the second always has one
	float constants[8][4];         // c0 on
	u32 constantCount;
};
// As GfxVkCopy_Draw records.
bool GfxVkCopy_Pass(VkCommandBuffer cmd, const GfxVkPass *pass);

// A shader from Direct3D 9 bytecode, for the renderer's own drawing. Null: GfxVk's error says why.
GfxVkShader *GfxVkShader_FromSm3(const u32 *tokens, u32 tokenCount);
