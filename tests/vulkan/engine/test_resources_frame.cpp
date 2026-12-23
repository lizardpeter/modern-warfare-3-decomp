// sources: vk_frame.cpp vk_resources_engine.cpp
// VkRecording and VkCommands record the texels written since the last use (VkResources_Flush), in the frame's order.
#include "check.h"

int main()
{
	if (!StartVulkan())
		return 1;
	enum { STEPS = 3 };
	GfxVkBuffer results;
	CHECK(GfxVkBuffer_Create(&results, STEPS * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true), "%s", gfxVk.error);
	VkTextureParms parms = {};
	parms.width = parms.height = parms.depth = parms.levels = 1;
	parms.usage = 0x200;
	parms.d3dFormat = 0x15;
	VkTexture *texture = VkTexture_Create(&parms);
	CHECK(texture, "%s", gfxVk.error);
	for (u32 step = 0; step < STEPS; step++)
	{
		const u32 texel = 0x01020304 * (step + 1);
		CHECK(VkTexture_Write(texture, 0, 0, 0, 0, 0, 1, 1, 1, &texel, 4, 4), "%s", gfxVk.error);
		CHECK(VkResources_Waiting(), "nothing waits");
		VkCommandBuffer cmd = VkCommands();
		CHECK(!VkResources_Waiting(), "step %u: the write wasn't recorded", step);
		GfxVkImage_Transition(cmd, &texture->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
		VkBufferImageCopy region = {};
		region.bufferOffset = step * 4;
		region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
		region.imageExtent = {1, 1, 1};
		vk.CmdCopyImageToBuffer(cmd, texture->image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, results.buffer, 1, &region);
	}
	VkRecording()->End();
	CHECK(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);
	GfxVk_WaitIdle();
	for (u32 step = 0; step < STEPS; step++)
		CHECK(((u32 *)results.allocation.mapped)[step] == 0x01020304 * (step + 1), "step %u read %08x", step,
			((u32 *)results.allocation.mapped)[step]);
	VkTexture_Release(texture);
	GfxVkBuffer_Destroy(&results);
	return Finish("resources in a frame");
}
