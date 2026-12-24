// Copies between textures, and back to the CPU (engine.h).

#include <string.h>

#include "engine.h"
#include "gfx_wide.h"
#include "vk_hdr.h"

static VkRect2D RectOf(const RECT *rect, const GfxVkImage *image)
{
	if (!rect)
		return {{0, 0}, {image->extent.width, image->extent.height}};
	const int width = rect->right - rect->left, height = rect->bottom - rect->top;
	// an empty one stays empty, which the copy refuses
	return {{rect->left, rect->top}, {width > 0 ? (u32)width : 0u, height > 0 ? (u32)height : 0u}};
}

bool VkTexture_StretchRect(VkTexture *from, const RECT *fromRect, VkTexture *to, const RECT *toRect, u32 d3dFilter)
{
	const VkCommandBuffer commands = VkCommands();
	if (!commands)
		return false;
	GfxVkCopy copy = {};
	copy.from = &from->image;
	copy.fromRect = RectOf(fromRect, copy.from);
	copy.to = &to->image;
	copy.toRect = RectOf(toRect, copy.to);
	copy.linear = d3dFilter == 2;
	GfxDevice *device = VkRecording();
	if (from->format.depth && from->image.samples != to->image.samples)
		return !fromRect && !toRect && device->ResolveDepthStencil(&from->image, &to->image);
	// a surface without alpha gives one that has it 1, whatever its unused bits hold
	const bool opaque = from->format.noAlpha && !to->format.noAlpha;
	if (!gfxVk.wideTargets)
		return GfxVkCopy_Rect(device, commands, &copy, opaque);
	VkHdr_Target(to);  // some are only ever copied to
	return GfxVkCopy_Rect(device, commands, &copy, opaque) && GfxVkWide_Copy(device, commands, &copy);
}

bool VkTexture_ReadBack(VkTexture *from, void *texels, u32 rowPitch)
{
	GfxVkImage *image = &from->image;
	if (from->format.depth || from->format.blockSize != 1 || image->samples != VK_SAMPLE_COUNT_1_BIT)
	{
		GfxVk_SetError("a render target that can't be read back", (int)from->d3dFormat);
		return false;
	}
	const u32 rowBytes = image->extent.width * from->format.blockBytes;
	GfxVkBuffer buffer;
	if (!VkCommands() || !GfxVkBuffer_CreateReadBack(&buffer, (VkDeviceSize)rowBytes * image->extent.height))
		return false;
	VkRecording()->CopyImageToBuffer(image, &buffer);
	const u64 position = GfxVk_Position();
	VkFrame_Flush();
	const bool finished = GfxVk_WaitFor(position);
	for (u32 y = 0; finished && y < image->extent.height; y++)
		memcpy((u8 *)texels + (size_t)y * rowPitch, (const u8 *)buffer.allocation.mapped + (size_t)y * rowBytes, rowBytes);
	GfxVkBuffer_Destroy(&buffer);
	return finished;
}
