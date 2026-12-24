// gfx_vk/vk_latency.cpp: NVIDIA Reflex and AMD Radeon Anti-Lag 2 (vk_latency.h).

#include "vk_latency.h"

#include <string.h>

GfxVkLatency gfxVkLatency;

// Longest wait for a driver to say a frame may start: past it the frame starts anyway (a driver that never answers must not
// stop the game).
static const uint64_t SLEEP_TIMEOUT = 100000000;  // 100 ms

static bool IsReflex(u32 mode)
{
	return mode == GFXVK_LATENCY_REFLEX || mode == GFXVK_LATENCY_REFLEX_BOOST;
}

static bool HasName(const VkExtensionProperties *available, u32 count, const char *name)
{
	for (u32 i = 0; i < count; i++)
		if (!strcmp(available[i].extensionName, name))
			return true;
	return false;
}

// The swap chain's sleep mode (the lock held).
static void ApplyReflexMode()
{
	const GfxVkLatency *latency = &gfxVkLatency;
	if (!latency->reflex || !latency->swapChain)
		return;
	VkLatencySleepModeInfoNV info = {VK_STRUCTURE_TYPE_LATENCY_SLEEP_MODE_INFO_NV};
	info.lowLatencyMode = IsReflex(latency->mode);
	info.lowLatencyBoost = latency->mode == GFXVK_LATENCY_REFLEX_BOOST;
	info.minimumIntervalUs = IsReflex(latency->mode) ? latency->intervalUs : 0;
	latency->SetLatencySleepModeNV(gfxVk.device, gfxVk.swap.swapchain, &info);
}

static void AntiLag(AmdAntiLagMode mode, AmdAntiLagStage stage, u64 frame)
{
	AmdAntiLagPresentationInfo presentation = {};
	presentation.sType = (VkStructureType)AMD_STRUCTURE_ANTI_LAG_PRESENTATION_INFO;
	presentation.stage = stage;
	presentation.frameIndex = frame;
	AmdAntiLagData data = {};
	data.sType = (VkStructureType)AMD_STRUCTURE_ANTI_LAG_DATA;
	data.mode = mode;
	// whole frames a second: rounded up, so that the driver never holds a frame longer than the game's own cap does
	data.maxFPS = mode == AMD_ANTI_LAG_ON && gfxVkLatency.intervalUs
		? (1000000 + gfxVkLatency.intervalUs - 1) / gfxVkLatency.intervalUs : 0;
	data.pPresentationInfo = mode == AMD_ANTI_LAG_ON ? &presentation : nullptr;
	gfxVkLatency.AntiLagUpdateAMD(gfxVk.device, &data);
}

// ---- the device ----------------------------------------------------------------------------------------------------
void *GfxVkLatency_Request(const VkExtensionProperties *available, u32 availableCount, const char **extensions,
	u32 *extensionCount, GfxVkLatencyFeatures *features, void *next)
{
	GfxVkLatency *latency = &gfxVkLatency;
	*features = {};
	features->presentId.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR;
	features->antiLag.sType = (VkStructureType)AMD_STRUCTURE_ANTI_LAG_FEATURES;
	latency->reflex = HasName(available, availableCount, VK_NV_LOW_LATENCY_2_EXTENSION_NAME)
		&& HasName(available, availableCount, VK_KHR_PRESENT_ID_EXTENSION_NAME);
	latency->antiLag = HasName(available, availableCount, "VK_AMD_anti_lag");
	VkPhysicalDeviceFeatures2 query = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
	if (latency->reflex)
		query.pNext = &features->presentId;
	if (latency->antiLag)
	{
		features->antiLag.pNext = query.pNext;
		query.pNext = &features->antiLag;
	}
	if (!query.pNext)
		return next;
	vk.GetPhysicalDeviceFeatures2(gfxVk.gpu, &query);
	latency->reflex = latency->reflex && features->presentId.presentId;
	latency->antiLag = latency->antiLag && features->antiLag.antiLag;
	if (latency->reflex)
	{
		extensions[(*extensionCount)++] = VK_NV_LOW_LATENCY_2_EXTENSION_NAME;
		extensions[(*extensionCount)++] = VK_KHR_PRESENT_ID_EXTENSION_NAME;
		features->presentId.pNext = next;
		next = &features->presentId;
	}
	if (latency->antiLag)
	{
		extensions[(*extensionCount)++] = "VK_AMD_anti_lag";
		features->antiLag.pNext = next;
		next = &features->antiLag;
	}
	return next;
}

bool GfxVkLatency_Create()
{
	GfxVkLatency *latency = &gfxVkLatency;
	const PFN_vkGetDeviceProcAddr get = vk.GetDeviceProcAddr;
	if (latency->reflex)
	{
		latency->SetLatencySleepModeNV = (PFN_vkSetLatencySleepModeNV)get(gfxVk.device, "vkSetLatencySleepModeNV");
		latency->LatencySleepNV = (PFN_vkLatencySleepNV)get(gfxVk.device, "vkLatencySleepNV");
		latency->SetLatencyMarkerNV = (PFN_vkSetLatencyMarkerNV)get(gfxVk.device, "vkSetLatencyMarkerNV");
		latency->GetLatencyTimingsNV = (PFN_vkGetLatencyTimingsNV)get(gfxVk.device, "vkGetLatencyTimingsNV");
		latency->reflex = latency->SetLatencySleepModeNV && latency->LatencySleepNV && latency->SetLatencyMarkerNV;
	}
	if (latency->antiLag)
	{
		latency->AntiLagUpdateAMD = (AmdAntiLagUpdate)get(gfxVk.device, "vkAntiLagUpdateAMD");
		latency->antiLag = latency->AntiLagUpdateAMD != nullptr;
	}
	GfxVkPlatform_Log(latency->reflex ? latency->antiLag ? "low latency: NVIDIA Reflex, AMD Anti-Lag 2 and the built-in mode"
		: "low latency: NVIDIA Reflex and the built-in mode"
		: latency->antiLag ? "low latency: AMD Anti-Lag 2 and the built-in mode"
		: "low latency: the built-in mode (the GPU's driver has neither VK_NV_low_latency2 nor VK_AMD_anti_lag)");
	if (!latency->reflex)
		return true;
	VkSemaphoreTypeCreateInfo type = {VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
	type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
	VkSemaphoreCreateInfo info = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
	info.pNext = &type;
	return vk.CreateSemaphore(gfxVk.device, &info, nullptr, &latency->sleep) == VK_SUCCESS;
}

void GfxVkLatency_Destroy()
{
	const GfxVkLatency old = gfxVkLatency;
	if (old.sleep)
		vk.DestroySemaphore(gfxVk.device, old.sleep, nullptr);
	gfxVkLatency = {};
	gfxVkLatency.now = old.now;
	gfxVkLatency.submitted = old.submitted;
	gfxVkLatency.presenting = old.presenting;
	gfxVkLatency.latch = old.latch;
}

bool GfxVkLatency_Has(u32 mode)
{
	switch (mode)
	{
	case GFXVK_LATENCY_OFF:
	case GFXVK_LATENCY_BUILT_IN:
		return true;
	case GFXVK_LATENCY_REFLEX:
	case GFXVK_LATENCY_REFLEX_BOOST:
		return gfxVkLatency.reflex;
	case GFXVK_LATENCY_ANTI_LAG:
		return gfxVkLatency.antiLag;
	default:
		return false;
	}
}

void GfxVkLatency_SetMode(u32 mode, u32 intervalUs)
{
	GfxVkLatency *latency = &gfxVkLatency;
	if (!GfxVkLatency_Has(mode) || (latency->mode == mode && latency->intervalUs == intervalUs))
		return;
	const u32 before = latency->mode;
	GfxVkPlatform_Lock(&latency->lock);
	latency->mode = mode;
	latency->intervalUs = intervalUs;
	if (IsReflex(before) || IsReflex(mode))
		ApplyReflexMode();
	GfxVkPlatform_Unlock(&latency->lock);
	if (before == GFXVK_LATENCY_ANTI_LAG && mode != before)
		AntiLag(AMD_ANTI_LAG_OFF, AMD_ANTI_LAG_STAGE_INPUT, 0);
}

// ---- the swap chain ------------------------------------------------------------------------------------------------
const void *GfxVkLatency_SwapChainInfo(VkSwapchainLatencyCreateInfoNV *info, const void *next)
{
	if (!gfxVkLatency.reflex)
		return next;
	*info = {VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV};
	info->latencyModeEnable = VK_TRUE;  // may be put in a low latency mode, not that it is
	info->pNext = next;
	return info;
}

void GfxVkLatency_SwapChainGone()
{
	GfxVkPlatform_Lock(&gfxVkLatency.lock);
	gfxVkLatency.swapChain = false;
	GfxVkPlatform_Unlock(&gfxVkLatency.lock);
}

void GfxVkLatency_SwapChainMade()
{
	GfxVkPlatform_Lock(&gfxVkLatency.lock);
	gfxVkLatency.swapChain = true;
	if (IsReflex(gfxVkLatency.mode))
		ApplyReflexMode();
	GfxVkPlatform_Unlock(&gfxVkLatency.lock);
}

// ---- the frame -----------------------------------------------------------------------------------------------------
bool GfxVkLatency_Sleep(u64 frame)
{
	GfxVkLatency *latency = &gfxVkLatency;
	if (latency->mode == GFXVK_LATENCY_ANTI_LAG)
	{
		AntiLag(AMD_ANTI_LAG_ON, AMD_ANTI_LAG_STAGE_INPUT, frame);
		return true;
	}
	if (!IsReflex(latency->mode))
		return false;
	VkLatencySleepInfoNV info = {VK_STRUCTURE_TYPE_LATENCY_SLEEP_INFO_NV};
	info.signalSemaphore = latency->sleep;
	info.value = latency->sleepValue + 1;
	// the call returns at once: it is the semaphore that is waited for, without the lock
	GfxVkPlatform_Lock(&latency->lock);
	const bool asked = latency->swapChain
		&& latency->LatencySleepNV(gfxVk.device, gfxVk.swap.swapchain, &info) == VK_SUCCESS;
	GfxVkPlatform_Unlock(&latency->lock);
	if (!asked)
		return false;
	const uint64_t value = ++latency->sleepValue;
	VkSemaphoreWaitInfo wait = {VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
	wait.semaphoreCount = 1;
	wait.pSemaphores = &latency->sleep;
	wait.pValues = &value;
	return vk.WaitSemaphores(gfxVk.device, &wait, SLEEP_TIMEOUT) == VK_SUCCESS;
}

void GfxVkLatency_Mark(u64 frame, VkLatencyMarkerNV marker)
{
	GfxVkLatency *latency = &gfxVkLatency;
	if (!IsReflex(latency->mode) || !frame)
		return;
	GfxVkPlatform_Lock(&latency->lock);
	if (latency->swapChain)
	{
		VkSetLatencyMarkerInfoNV info = {VK_STRUCTURE_TYPE_SET_LATENCY_MARKER_INFO_NV};
		info.presentID = frame;
		info.marker = marker;
		latency->SetLatencyMarkerNV(gfxVk.device, gfxVk.swap.swapchain, &info);
	}
	GfxVkPlatform_Unlock(&latency->lock);
}

double GfxVkLatency_Report()
{
	GfxVkLatency *latency = &gfxVkLatency;
	if (!IsReflex(latency->mode) || !latency->GetLatencyTimingsNV)
		return 0;
	enum { FRAMES = 64 };  // as many as the driver keeps
	static VkLatencyTimingsFrameReportNV timings[FRAMES];
	for (VkLatencyTimingsFrameReportNV &timing : timings)
		timing = {VK_STRUCTURE_TYPE_LATENCY_TIMINGS_FRAME_REPORT_NV};
	VkGetLatencyMarkerInfoNV info = {VK_STRUCTURE_TYPE_GET_LATENCY_MARKER_INFO_NV};
	info.timingCount = FRAMES;
	info.pTimings = timings;
	GfxVkPlatform_Lock(&latency->lock);
	const bool asked = latency->swapChain;
	if (asked)
		latency->GetLatencyTimingsNV(gfxVk.device, gfxVk.swap.swapchain, &info);
	GfxVkPlatform_Unlock(&latency->lock);
	double sum = 0;
	u32 count = 0;
	for (u32 i = 0; asked && i < info.timingCount && i < FRAMES; i++)
	{
		const uint64_t input = timings[i].inputSampleTimeUs ? timings[i].inputSampleTimeUs : timings[i].simStartTimeUs;
		if (!input || timings[i].gpuRenderEndTimeUs <= input)
			continue;  // not finished, or not measured
		sum += (double)(timings[i].gpuRenderEndTimeUs - input);
		count++;
	}
	return count ? sum / count : 0;
}

double GfxVkLatency_Now()
{
	return gfxVkLatency.now ? gfxVkLatency.now() : 0;
}

void GfxVkLatency_BeforeSubmit(VkLatencySubmissionPresentIdNV *chain, VkSubmitInfo2 *submit, bool last)
{
	GfxVkLatency *latency = &gfxVkLatency;
	if (latency->drawn <= latency->presented)
		latency->drawn = 0;  // presented already (a frame drawn again): this one goes without a number
	if (last && latency->latch)
		latency->latch(latency->drawn);
	if (latency->reflex && latency->drawn)
	{
		*chain = {VK_STRUCTURE_TYPE_LATENCY_SUBMISSION_PRESENT_ID_NV};
		chain->pNext = submit->pNext;
		chain->presentID = latency->drawn;
		submit->pNext = chain;
	}
	if (!latency->submitting)
		GfxVkLatency_Mark(latency->drawn, VK_LATENCY_MARKER_RENDERSUBMIT_START_NV);
	latency->submitting = true;
}

void GfxVkLatency_AfterSubmit(u64 position, bool last)
{
	GfxVkLatency *latency = &gfxVkLatency;
	if (!last)
		return;
	GfxVkLatency_Mark(latency->drawn, VK_LATENCY_MARKER_RENDERSUBMIT_END_NV);
	latency->submitting = false;
	if (latency->submitted)
		latency->submitted(latency->drawn, position);
	latency->waited = 0;
}

void GfxVkLatency_BeforePresent(GfxVkLatencyPresent *chain, VkPresentInfoKHR *present)
{
	GfxVkLatency *latency = &gfxVkLatency;
	if (latency->drawn)
		latency->presented = latency->drawn;
	if (latency->reflex && latency->drawn)
	{
		chain->id = latency->drawn;
		chain->info = {VK_STRUCTURE_TYPE_PRESENT_ID_KHR};
		chain->info.pNext = present->pNext;
		chain->info.swapchainCount = 1;
		chain->info.pPresentIds = &chain->id;
		present->pNext = &chain->info;
	}
	GfxVkLatency_Mark(latency->drawn, VK_LATENCY_MARKER_PRESENT_START_NV);
	if (latency->presenting)
		latency->presenting(false);
	if (latency->mode == GFXVK_LATENCY_ANTI_LAG && latency->drawn)
		AntiLag(AMD_ANTI_LAG_ON, AMD_ANTI_LAG_STAGE_PRESENT, latency->drawn);
}

void GfxVkLatency_AfterPresent()
{
	if (gfxVkLatency.presenting)
		gfxVkLatency.presenting(true);
	GfxVkLatency_Mark(gfxVkLatency.drawn, VK_LATENCY_MARKER_PRESENT_END_NV);
}

void GfxVkLatency_FrameEnded()
{
	gfxVkLatency.drawn = 0;
}
