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
// Records the copy, outside a render pass. Whoever records in the same command buffer has its bindings to give again
// (GfxDevice::Continue).
bool GfxVkCopy_Draw(VkCommandBuffer cmd, const GfxVkCopy *copy);
void GfxVkCopy_Shutdown();

// A shader from Direct3D 9 bytecode, for the renderer's own drawing. Null: GfxVk's error says why.
GfxVkShader *GfxVkShader_FromSm3(const u32 *tokens, u32 tokenCount);
