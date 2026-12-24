// gfx_vk/vk_latency.h: the vendors' low latency modes in the device layer (P0042; docs/vulkan.md "Low latency"). Each holds
// the game back at the start of a frame, before the frame reads its input, so that the frame doesn't then wait in a queue
// behind others. From black-ops-2-decomp's vk_latency.
// - NVIDIA Reflex, VK_NV_low_latency2: the driver decides the wait (GfxVkLatency_Sleep) from the markers each frame sets on
//   its way.
// - AMD Radeon Anti-Lag 2, VK_AMD_anti_lag: the driver waits inside GfxVkLatency_Sleep, and is told of the frame's present.
// - The built-in mode, for any GPU, needs nothing of the driver: the waiting is the caller's (engine/r_latency.cpp).
//
// Frames are named by numbers the caller counts up, one per frame of the game. The frame a thread works on is the one it
// passes to GfxVkLatency_Mark; what the render thread records, submits and presents belongs to gfxVkLatency.drawn.
#pragma once

#include "vk_device.h"
#include "vk_platform.h"

enum GfxVkLatencyMode : u32
{
	GFXVK_LATENCY_OFF,
	GFXVK_LATENCY_BUILT_IN,
	GFXVK_LATENCY_REFLEX,
	GFXVK_LATENCY_REFLEX_BOOST,  // and the GPU's clocks kept up when the CPU is the limit
	GFXVK_LATENCY_ANTI_LAG,
	GFXVK_LATENCY_MODES,
};

// VK_AMD_anti_lag, which the Khronos headers here are too old for (theirs have the same names less the prefix).
enum : int
{
	AMD_STRUCTURE_ANTI_LAG_FEATURES = 1000476000,           // VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ANTI_LAG_FEATURES_AMD
	AMD_STRUCTURE_ANTI_LAG_DATA = 1000476001,               // VK_STRUCTURE_TYPE_ANTI_LAG_DATA_AMD
	AMD_STRUCTURE_ANTI_LAG_PRESENTATION_INFO = 1000476002,  // VK_STRUCTURE_TYPE_ANTI_LAG_PRESENTATION_INFO_AMD
};
struct AmdAntiLagFeatures { VkStructureType sType; void *pNext; VkBool32 antiLag; };
enum AmdAntiLagMode : int { AMD_ANTI_LAG_DRIVER_CONTROL = 0, AMD_ANTI_LAG_ON = 1, AMD_ANTI_LAG_OFF = 2 };
enum AmdAntiLagStage : int { AMD_ANTI_LAG_STAGE_INPUT = 0, AMD_ANTI_LAG_STAGE_PRESENT = 1 };
struct AmdAntiLagPresentationInfo { VkStructureType sType; void *pNext; AmdAntiLagStage stage; uint64_t frameIndex; };
struct AmdAntiLagData { VkStructureType sType; const void *pNext; AmdAntiLagMode mode; uint32_t maxFPS; const AmdAntiLagPresentationInfo *pPresentationInfo; };
typedef void (VKAPI_PTR *AmdAntiLagUpdate)(VkDevice device, const AmdAntiLagData *data);

struct GfxVkLatency
{
	bool reflex, antiLag;            // the device has the extension, and it is enabled
	PFN_vkSetLatencySleepModeNV SetLatencySleepModeNV;
	PFN_vkLatencySleepNV LatencySleepNV;
	PFN_vkSetLatencyMarkerNV SetLatencyMarkerNV;
	PFN_vkGetLatencyTimingsNV GetLatencyTimingsNV;
	AmdAntiLagUpdate AntiLagUpdateAMD;
	VkSemaphore sleep;               // timeline: Reflex signals it when the frame may start
	u64 sleepValue;
	volatile u32 mode;               // GfxVkLatencyMode, set between frames by the thread that sleeps
	u32 intervalUs;                  // the shortest time between frames the driver is told: the frame cap's, or 0
	bool swapChain;                  // there is a swap chain, and it isn't being replaced
	GfxVkMutex lock;                 // `swapChain`, and the calls that name it from another thread than the render thread
	// the render thread's
	u64 drawn;                       // its frame; 0: what it submits isn't one of the game's frames
	u64 presented;                   // the last number given to a present (they must go up)
	bool submitting;                 // the frame's first submission has been marked
	double waited;                   // microseconds it waited since the last frame for a frame slot and an image
	// The caller's, all called on the render thread; null where nobody listens. They stay when the device goes.
	double (*now)();                 // a clock in microseconds
	void (*submitted)(u64 frame, u64 position);  // right after a frame's last submission, finished once GfxVk_Reached
	void (*presenting)(bool returned);           // before and after each present call
	// For the late latch: right before a frame's last submission, its commands recorded. What the GPU reads from memory the
	// CPU can write may still be changed.
	void (*latch)(u64 frame);
};
extern GfxVkLatency gfxVkLatency;

bool GfxVkLatency_Has(u32 mode);
// The mode and the frame cap's interval in microseconds (0: none) from the next sleep on. The thread that sleeps.
void GfxVkLatency_SetMode(u32 mode, u32 intervalUs);
// The start of frame `frame`, before it reads its input: returns when the driver thinks it should. False when the driver
// didn't decide (another mode, no swap chain, an error).
bool GfxVkLatency_Sleep(u64 frame);
void GfxVkLatency_Mark(u64 frame, VkLatencyMarkerNV marker);
// Reflex's own measure of its last frames, input to the end of the GPU's work, in microseconds; 0 when there is none.
double GfxVkLatency_Report();

// ---- vk_device.cpp's -----------------------------------------------------------------------------------------------
struct GfxVkLatencyFeatures
{
	VkPhysicalDevicePresentIdFeaturesKHR presentId;
	AmdAntiLagFeatures antiLag;
};
// What of the two the GPU has is added to the extensions to enable, and its features ahead of `next`: the chain's new head.
void *GfxVkLatency_Request(const VkExtensionProperties *available, u32 availableCount, const char **extensions,
	u32 *extensionCount, GfxVkLatencyFeatures *features, void *next);
bool GfxVkLatency_Create();  // the device exists; false without the semaphore
void GfxVkLatency_Destroy();
// Around the swap chain's replacement: from the first on no thread names it, and the new one, which starts in no mode, is told
// the mode by the second.
const void *GfxVkLatency_SwapChainInfo(VkSwapchainLatencyCreateInfoNV *info, const void *next);
void GfxVkLatency_SwapChainGone();
void GfxVkLatency_SwapChainMade();
// Around each of the frame's submissions, and its present.
void GfxVkLatency_BeforeSubmit(VkLatencySubmissionPresentIdNV *chain, VkSubmitInfo2 *submit, bool last);
void GfxVkLatency_AfterSubmit(u64 position, bool last);
struct GfxVkLatencyPresent
{
	VkPresentIdKHR info;
	uint64_t id;
};
void GfxVkLatency_BeforePresent(GfxVkLatencyPresent *chain, VkPresentInfoKHR *present);
void GfxVkLatency_AfterPresent();
void GfxVkLatency_FrameEnded();  // shown or not
// Around the render thread's waits within a frame.
double GfxVkLatency_Now();
