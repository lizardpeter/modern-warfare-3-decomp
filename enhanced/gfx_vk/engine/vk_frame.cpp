// The frame the render thread records (engine.h).

#include "engine.h"

static GfxDevice s_device;
static VkCommandBuffer s_commands;  // null between a present and the next use

GfxDevice *VkRecording()
{
	if (!s_commands)
	{
		s_commands = GfxVk_BeginFrame();
		if (!s_commands)
			return nullptr;
		s_device.Begin(s_commands);
	}
	if (VkResources_Waiting())
	{
		s_device.EndPass();
		VkResources_Flush(s_commands);
	}
	return &s_device;
}

VkCommandBuffer VkCommands()
{
	GfxDevice *device = VkRecording();
	if (!device)
		return VK_NULL_HANDLE;
	device->EndPass();
	return s_commands;
}
