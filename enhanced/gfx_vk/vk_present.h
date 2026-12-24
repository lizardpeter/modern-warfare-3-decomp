// gfx_vk/vk_present.h: what the swap chain asks of the window system beyond plain Vulkan: exclusive full screen
// (VK_EXT_full_screen_exclusive) and HDR colour spaces (VK_EXT_swapchain_colorspace, VK_EXT_hdr_metadata). Each is used
// where the driver has it. docs/vulkan.md, "Presentation".
#pragma once

#include "vk_device.h"

// ---- start-up (vk_device.cpp) ----------------------------------------------------------------------------------
enum { GFXVK_PRESENT_EXTENSIONS = 2 };
// Adds the names of the extensions there are to `out`, at most GFXVK_PRESENT_EXTENSIONS; how many.
u32 GfxVkPresent_InstanceExtensions(const char **out);
u32 GfxVkPresent_DeviceExtensions(const VkExtensionProperties *available, u32 count, const char **out);
void GfxVkPresent_LoadFunctions();

// ---- the surface, as the swap chain to be made is to use it --------------------------------------------------------
VkResult GfxVkPresent_Capabilities(VkSurfaceCapabilitiesKHR *caps);
u32 GfxVkPresent_Modes(VkPresentModeKHR *modes, u32 capacity);
// VkSwapchainCreateInfoKHR's chain, or null.
const void *GfxVkPresent_SwapChainNext();
// A swap chain was made (its metadata is given), or one is about to go.
void GfxVkPresent_Made();

// ---- exclusive full screen -----------------------------------------------------------------------------------------
// The program takes the monitor and gives it back (application controlled). The swap chain of a window that wants it is
// made, taken for and given back on the window's thread alone, with no frame being recorded: drivers send the window
// messages meanwhile, and a thread waiting for the one that must answer them would wait for ever.
bool GfxVkPresent_HasExclusive();
// The monitor (HMONITOR) the next swap chain is for, or null: a window like any other.
void GfxVkPresent_SetExclusive(void *monitor);
// Whether the swap chain there is was made for it, so that the monitor can be taken.
bool GfxVkPresent_MadeExclusive();
bool GfxVkPresent_TakeMonitor();   // false: not now, or never
void GfxVkPresent_GiveMonitor();   // nothing when it isn't held
bool GfxVkPresent_HoldsMonitor();
// The driver took the monitor away (VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT). From any thread.
void GfxVkPresent_MonitorLost();

// ---- HDR -----------------------------------------------------------------------------------------------------------
enum GfxVkColorOutput : u32
{
	GFXVK_OUTPUT_SDR,              // sRGB, as the game made it
	GFXVK_OUTPUT_PQ,               // BT.2020 primaries, SMPTE ST 2084: the swap chain's values are code / 1023
	GFXVK_OUTPUT_SCRGB,            // BT.709 primaries, linear, 1.0 is 80 cd/m2 (floats)
};
struct GfxVkHdrRange               // cd/m2
{
	float peak, black, fullFrame;  // the brightest highlight, the darkest black, the brightest whole picture
};
// What the next swap chain should show; null: SDR. A surface without an HDR format shows SDR.
void GfxVkPresent_SetHdr(const GfxVkHdrRange *range);
// The metadata of the swap chain there is.
void GfxVkPresent_SetRange(const GfxVkHdrRange *range);
// The surface's format to use, and what it shows; false: none shows colours as they are.
bool GfxVkPresent_PickFormat(const VkSurfaceFormatKHR *formats, u32 count, VkSurfaceFormatKHR *out);
bool GfxVkPresent_OffersHdr();  // the surface had an HDR format when the last swap chain was made; any thread's
GfxVkColorOutput GfxVkPresent_Output();  // of the swap chain there is
