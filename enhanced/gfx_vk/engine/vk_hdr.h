// HDR (vk_hdr.cpp, hdr_display.cpp): the settings, when it is on, and the frame's way through gfx_wide.h. docs/vulkan.md, "HDR".
#pragma once

#include "engine.h"

// r_hdr and what goes with it. Beside R_RegisterDvars.
void VkHdr_RegisterDvars();
bool VkHdr_Wanted();  // r_hdr is on

// ---- the render thread's ---------------------------------------------------------------------------------------
// A texture becomes the first colour target, or is copied to: one the scene goes through gets its second image.
void VkHdr_Target(VkTexture *texture);
// The scene and its post effects are finished (`any`: there was one), and the interface is drawn over them from here on.
void VkHdr_EndScene(bool any);
// The back buffer brought to an image of a swap chain that shows HDR (GfxVkPresent_Output).
bool VkHdr_Show(GfxVkImage *backBuffer, GfxVkImage *to);
// After a frame: HDR goes on or off as the settings and the monitor say.
void VkHdr_NextFrame();
void VkHdr_SetGammaRamp(const D3DGAMMARAMP *ramp, bool changes);
void VkHdr_Stop();

// ---- the monitor (hdr_display.cpp) -------------------------------------------------------------------------------
struct VkHdrMonitor
{
	bool hdr;                      // Windows sends it HDR
	float peak, black, fullFrame;  // cd/m2, as it says; 0: it doesn't
};
// Looks again, when anything changed, at the monitor the window is on. The window's thread's; twice a second at most.
void VkHdrMonitor_Update(void *window);
VkHdrMonitor VkHdrMonitor_Get();  // any thread's
