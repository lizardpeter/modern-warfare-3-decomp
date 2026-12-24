// Exclusive full screen and HDR colour spaces for the swap chain (vk_present.h).

#include <string.h>

#include "vk_platform.h"
#include "vk_present.h"

// VK_EXT_full_screen_exclusive, declared here instead of through vulkan_win32.h (which wants the Windows SDK's types).
enum
{
	STRUCTURE_FULL_SCREEN_EXCLUSIVE_INFO = 1000255000,
	STRUCTURE_FULL_SCREEN_EXCLUSIVE_WIN32_INFO = 1000255001,
	STRUCTURE_CAPABILITIES_FULL_SCREEN_EXCLUSIVE = 1000255002,
	FULL_SCREEN_EXCLUSIVE_APPLICATION_CONTROLLED = 3,
};
struct FullScreenExclusiveInfo
{
	VkStructureType sType;
	const void *pNext;
	int fullScreenExclusive;
};
struct FullScreenExclusiveWin32Info
{
	VkStructureType sType;
	const void *pNext;
	void *hmonitor;
};
struct CapabilitiesFullScreenExclusive
{
	VkStructureType sType;
	void *pNext;
	VkBool32 fullScreenExclusiveSupported;
};
typedef VkResult (VKAPI_PTR *ExclusiveFunction)(VkDevice, VkSwapchainKHR);
typedef VkResult (VKAPI_PTR *PresentModes2Function)(VkPhysicalDevice, const VkPhysicalDeviceSurfaceInfo2KHR *, uint32_t *,
	VkPresentModeKHR *);

static struct
{
	bool surfaceQueries;           // VK_KHR_get_surface_capabilities2
	bool colorSpaces;              // VK_EXT_swapchain_colorspace
	bool exclusiveExtension, metadataExtension;
	PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR getCapabilities;
	PresentModes2Function getPresentModes;
	ExclusiveFunction acquire, release;
	PFN_vkSetHdrMetadataEXT setMetadata;

	void *monitor;                 // asked for
	FullScreenExclusiveInfo exclusive;
	FullScreenExclusiveWin32Info win32;
	bool madeExclusive, held;

	bool hdr, offersHdr;
	GfxVkHdrRange range;
} s;

// ---- start-up ----------------------------------------------------------------------------------------------
static bool Has(const VkExtensionProperties *list, u32 count, const char *name)
{
	for (u32 i = 0; i < count; i++)
		if (!strcmp(list[i].extensionName, name))
			return true;
	return false;
}

u32 GfxVkPresent_InstanceExtensions(const char **out)
{
	memset(&s, 0, sizeof(s));
	VkExtensionProperties available[128];
	u32 count = 128;
	const VkResult result = vk.EnumerateInstanceExtensionProperties(nullptr, &count, available);
	if (result != VK_SUCCESS && result != VK_INCOMPLETE)
		return 0;
	u32 used = 0;
	s.surfaceQueries = Has(available, count, "VK_KHR_get_surface_capabilities2");
	if (s.surfaceQueries)
		out[used++] = "VK_KHR_get_surface_capabilities2";
	s.colorSpaces = Has(available, count, "VK_EXT_swapchain_colorspace");
	if (s.colorSpaces)
		out[used++] = "VK_EXT_swapchain_colorspace";
	return used;
}

u32 GfxVkPresent_DeviceExtensions(const VkExtensionProperties *available, u32 count, const char **out)
{
	u32 used = 0;
	s.exclusiveExtension = s.surfaceQueries && Has(available, count, "VK_EXT_full_screen_exclusive");
	if (s.exclusiveExtension)
		out[used++] = "VK_EXT_full_screen_exclusive";
	s.metadataExtension = Has(available, count, "VK_EXT_hdr_metadata");
	if (s.metadataExtension)
		out[used++] = "VK_EXT_hdr_metadata";
	return used;
}

void GfxVkPresent_LoadFunctions()
{
	if (s.exclusiveExtension)
	{
		s.getCapabilities = (PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR)vk.GetInstanceProcAddr(gfxVk.instance,
			"vkGetPhysicalDeviceSurfaceCapabilities2KHR");
		s.getPresentModes = (PresentModes2Function)vk.GetInstanceProcAddr(gfxVk.instance,
			"vkGetPhysicalDeviceSurfacePresentModes2EXT");
		s.acquire = (ExclusiveFunction)vk.GetDeviceProcAddr(gfxVk.device, "vkAcquireFullScreenExclusiveModeEXT");
		s.release = (ExclusiveFunction)vk.GetDeviceProcAddr(gfxVk.device, "vkReleaseFullScreenExclusiveModeEXT");
	}
	if (s.metadataExtension)
		s.setMetadata = (PFN_vkSetHdrMetadataEXT)vk.GetDeviceProcAddr(gfxVk.device, "vkSetHdrMetadataEXT");
}

// ---- the surface -------------------------------------------------------------------------------------------
const void *GfxVkPresent_SwapChainNext()
{
	if (!s.monitor)
		return nullptr;
	s.win32 = {(VkStructureType)STRUCTURE_FULL_SCREEN_EXCLUSIVE_WIN32_INFO, nullptr, s.monitor};
	s.exclusive = {(VkStructureType)STRUCTURE_FULL_SCREEN_EXCLUSIVE_INFO, &s.win32, FULL_SCREEN_EXCLUSIVE_APPLICATION_CONTROLLED};
	return &s.exclusive;
}

static VkPhysicalDeviceSurfaceInfo2KHR SurfaceInfo()
{
	VkPhysicalDeviceSurfaceInfo2KHR info = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SURFACE_INFO_2_KHR};
	info.pNext = GfxVkPresent_SwapChainNext();
	info.surface = gfxVk.swap.surface;
	return info;
}

VkResult GfxVkPresent_Capabilities(VkSurfaceCapabilitiesKHR *caps)
{
	if (s.monitor)
	{
		const VkPhysicalDeviceSurfaceInfo2KHR info = SurfaceInfo();
		CapabilitiesFullScreenExclusive exclusive = {(VkStructureType)STRUCTURE_CAPABILITIES_FULL_SCREEN_EXCLUSIVE, nullptr, VK_FALSE};
		VkSurfaceCapabilities2KHR out = {VK_STRUCTURE_TYPE_SURFACE_CAPABILITIES_2_KHR};
		out.pNext = &exclusive;
		const VkResult result = s.getCapabilities(gfxVk.gpu, &info, &out);
		if (result == VK_SUCCESS && exclusive.fullScreenExclusiveSupported)
		{
			*caps = out.surfaceCapabilities;
			return result;
		}
		s.monitor = nullptr;  // not on this monitor: a window over it (the caller sees MadeExclusive)
	}
	return vk.GetPhysicalDeviceSurfaceCapabilitiesKHR(gfxVk.gpu, gfxVk.swap.surface, caps);
}

u32 GfxVkPresent_Modes(VkPresentModeKHR *modes, u32 capacity)
{
	u32 count = capacity;
	if (s.monitor && s.getPresentModes)  // there can be others in exclusive full screen
	{
		const VkPhysicalDeviceSurfaceInfo2KHR info = SurfaceInfo();
		const VkResult result = s.getPresentModes(gfxVk.gpu, &info, &count, modes);
		if (result == VK_SUCCESS || result == VK_INCOMPLETE)
			return count;
		count = capacity;
	}
	const VkResult result = vk.GetPhysicalDeviceSurfacePresentModesKHR(gfxVk.gpu, gfxVk.swap.surface, &count, modes);
	return result == VK_SUCCESS || result == VK_INCOMPLETE ? count : 0;
}

// ---- exclusive full screen ---------------------------------------------------------------------------------
bool GfxVkPresent_HasExclusive()
{
	return s.getCapabilities && s.acquire && s.release;
}

void GfxVkPresent_SetExclusive(void *monitor)
{
	s.monitor = GfxVkPresent_HasExclusive() ? monitor : nullptr;
}

bool GfxVkPresent_MadeExclusive()
{
	return s.madeExclusive;
}

bool GfxVkPresent_HoldsMonitor()
{
	return __atomic_load_n(&s.held, __ATOMIC_ACQUIRE);
}

bool GfxVkPresent_TakeMonitor()
{
	if (!s.madeExclusive || !gfxVk.swap.swapchain)
		return false;
	if (!GfxVkPresent_HoldsMonitor())
		__atomic_store_n(&s.held, s.acquire(gfxVk.device, gfxVk.swap.swapchain) == VK_SUCCESS, __ATOMIC_RELEASE);
	return GfxVkPresent_HoldsMonitor();
}

void GfxVkPresent_GiveMonitor()
{
	if (__atomic_exchange_n(&s.held, false, __ATOMIC_ACQ_REL))
		s.release(gfxVk.device, gfxVk.swap.swapchain);
}

void GfxVkPresent_MonitorLost()
{
	__atomic_store_n(&s.held, false, __ATOMIC_RELEASE);
}

// ---- HDR ---------------------------------------------------------------------------------------------------
void GfxVkPresent_SetHdr(const GfxVkHdrRange *range)
{
	s.hdr = range != nullptr;
	if (range)
		s.range = *range;
}

GfxVkColorOutput GfxVkPresent_Output()
{
	return gfxVk.swap.format.colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT ? GFXVK_OUTPUT_PQ
		: gfxVk.swap.format.colorSpace == VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT ? GFXVK_OUTPUT_SCRGB : GFXVK_OUTPUT_SDR;
}

// SDR colours are given to the display as the game made them, sRGB already: a format that converted them once more on the
// way would be wrong, so an sRGB one is no choice at all. For HDR ten bits of PQ come before scRGB's floats, which are
// twice the size and which the desktop or the driver has to turn into the former anyway.
static int FormatRank(const VkSurfaceFormatKHR *format, bool hdr)
{
	const bool tenBits = format->format == VK_FORMAT_A2B10G10R10_UNORM_PACK32 || format->format == VK_FORMAT_A2R10G10B10_UNORM_PACK32;
	if (hdr && tenBits && format->colorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT)
		return 5;
	if (hdr && format->format == VK_FORMAT_R16G16B16A16_SFLOAT && format->colorSpace == VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT)
		return 4;
	if (format->colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR)
		return 0;
	return format->format == VK_FORMAT_B8G8R8A8_UNORM ? 3  // the back buffer's own
		: format->format == VK_FORMAT_R8G8B8A8_UNORM ? 2 : tenBits ? 1 : 0;
}

bool GfxVkPresent_PickFormat(const VkSurfaceFormatKHR *formats, u32 count, VkSurfaceFormatKHR *out)
{
	int best = 0;
	bool offers = false;
	for (u32 i = 0; i < count; i++)
	{
		offers |= s.colorSpaces && FormatRank(&formats[i], true) >= 4;
		const int rank = FormatRank(&formats[i], s.hdr && s.colorSpaces);
		if (rank > best)
		{
			best = rank;
			*out = formats[i];
		}
	}
	__atomic_store_n(&s.offersHdr, offers, __ATOMIC_RELEASE);
	return best > 0;
}

bool GfxVkPresent_OffersHdr()
{
	return __atomic_load_n(&s.offersHdr, __ATOMIC_ACQUIRE);
}

void GfxVkPresent_SetRange(const GfxVkHdrRange *range)
{
	s.range = *range;
	if (!s.setMetadata || !gfxVk.swap.swapchain || GfxVkPresent_Output() == GFXVK_OUTPUT_SDR)
		return;
	// the colours are the game's, BT.709's, inside a BT.2020 signal
	VkHdrMetadataEXT metadata = {VK_STRUCTURE_TYPE_HDR_METADATA_EXT};
	metadata.displayPrimaryRed = {0.640f, 0.330f};
	metadata.displayPrimaryGreen = {0.300f, 0.600f};
	metadata.displayPrimaryBlue = {0.150f, 0.060f};
	metadata.whitePoint = {0.3127f, 0.3290f};
	metadata.maxLuminance = range->peak;
	metadata.minLuminance = range->black;
	metadata.maxContentLightLevel = range->peak;
	metadata.maxFrameAverageLightLevel = range->fullFrame;
	s.setMetadata(gfxVk.device, 1, &gfxVk.swap.swapchain, &metadata);
}

void GfxVkPresent_Made()
{
	s.madeExclusive = s.monitor != nullptr;
	GfxVkPresent_SetRange(&s.range);
}
