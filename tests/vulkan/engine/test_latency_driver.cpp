// sources:
// The vendors' low latency modes in the device layer (vk_latency.cpp, P0042), with a driver that says it has their
// extensions: the real one behind a few functions of the test's, which write down every call the extensions are about. After
// black-ops-2-decomp's tests/vulkan/device_runner.cpp.
//   What is asked of the device and the swap chain, for each vendor and for none; every call in its order with its frame's
//   number, submissions and presents included, flushes in the middle of a frame too; the frame cap told to the driver; a new
//   swap chain put in the mode again; a frame drawn twice, and one that isn't shown; a driver that never answers.
#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

#include <string.h>

#include "check.h"
#include "vk_latency.h"

extern PFN_vkGetInstanceProcAddr (*hostStandIn)(PFN_vkGetInstanceProcAddr real);

namespace fake {

bool nvidia, amd;               // what the driver says it has
bool noPresentId;               // an NVIDIA driver without the present ids' feature
bool answers = true;            // Reflex's sleep signals its semaphore
std::vector<std::string> extensions;  // the device was made with
bool presentIdFeature, antiLagFeature, latencySwapChain;
std::vector<std::string> calls;
std::vector<VkLatencyTimingsFrameReportNV> timings;

PFN_vkGetInstanceProcAddr getInstance;
PFN_vkGetDeviceProcAddr getDevice;
PFN_vkEnumerateDeviceExtensionProperties enumerate;
PFN_vkGetPhysicalDeviceFeatures2 features;
PFN_vkCreateDevice createDevice;
PFN_vkCreateSwapchainKHR createSwapChain;
PFN_vkQueueSubmit2 submit;
PFN_vkQueuePresentKHR present;

void Note(const char *what, u64 a = 0, u64 b = 0)
{
	char line[96];
	snprintf(line, sizeof(line), "%s %llu %llu", what, a, b);
	calls.push_back(line);
}

// Unlinks the structures of a chain the real driver doesn't know; `see` is shown each.
template <typename See>
const void *Strip(const void *chain, See see)
{
	VkBaseOutStructure *first = nullptr, *last = nullptr;
	for (VkBaseOutStructure *at = (VkBaseOutStructure *)chain, *next; at; at = next)
	{
		next = at->pNext;
		if (see(at))
			continue;
		if (last)
			last->pNext = at;
		else
			first = at;
		last = at;
	}
	if (last)
		last->pNext = nullptr;
	return first;
}

VkResult VKAPI_PTR Enumerate(VkPhysicalDevice gpu, const char *layer, uint32_t *count, VkExtensionProperties *out)
{
	const uint32_t room = *count;
	const VkResult result = enumerate(gpu, layer, count, out);
	// the real driver's own: one with present ids would answer for itself
	uint32_t kept = 0;
	for (uint32_t i = 0; i < *count; i++)
		if (strcmp(out[i].extensionName, VK_KHR_PRESENT_ID_EXTENSION_NAME))
			out[kept++] = out[i];
	*count = kept;
	const auto add = [&](const char *name) {
		if (*count < room)
			strcpy(out[(*count)++].extensionName, name);
	};
	if (nvidia)
	{
		add(VK_NV_LOW_LATENCY_2_EXTENSION_NAME);
		add(VK_KHR_PRESENT_ID_EXTENSION_NAME);
	}
	if (amd)
		add("VK_AMD_anti_lag");
	return result;
}

void VKAPI_PTR Features(VkPhysicalDevice gpu, VkPhysicalDeviceFeatures2 *out)
{
	void *before = out->pNext;
	int own = 0, others = 0;
	for (VkBaseOutStructure *at = (VkBaseOutStructure *)out->pNext; at; at = at->pNext)
	{
		if (at->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR)
			((VkPhysicalDevicePresentIdFeaturesKHR *)at)->presentId = nvidia && !noPresentId, own++;
		else if ((int)at->sType == AMD_STRUCTURE_ANTI_LAG_FEATURES)
			((AmdAntiLagFeatures *)at)->antiLag = amd, own++;
		else
			others++;
	}
	CHECK(!own || !others, "the vendors' features are asked for on their own");
	if (own)
		out->pNext = nullptr;
	features(gpu, out);
	out->pNext = before;
}

VkResult VKAPI_PTR CreateDevice(VkPhysicalDevice gpu, const VkDeviceCreateInfo *info, const VkAllocationCallbacks *a, VkDevice *out)
{
	VkDeviceCreateInfo real = *info;
	std::vector<const char *> names;
	extensions.clear();
	presentIdFeature = antiLagFeature = false;
	for (uint32_t i = 0; i < info->enabledExtensionCount; i++)
	{
		const char *name = info->ppEnabledExtensionNames[i];
		if (!strcmp(name, VK_NV_LOW_LATENCY_2_EXTENSION_NAME) || !strcmp(name, VK_KHR_PRESENT_ID_EXTENSION_NAME) || !strcmp(name, "VK_AMD_anti_lag"))
			extensions.push_back(name);
		else
			names.push_back(name);
	}
	real.enabledExtensionCount = (uint32_t)names.size();
	real.ppEnabledExtensionNames = names.data();
	real.pNext = Strip(info->pNext, [](const VkBaseOutStructure *s) {
		if (s->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR)
			return presentIdFeature = ((const VkPhysicalDevicePresentIdFeaturesKHR *)s)->presentId, true;
		if ((int)s->sType == AMD_STRUCTURE_ANTI_LAG_FEATURES)
			return antiLagFeature = ((const AmdAntiLagFeatures *)s)->antiLag, true;
		return false;
	});
	return createDevice(gpu, &real, a, out);
}

VkResult VKAPI_PTR CreateSwapChain(VkDevice device, const VkSwapchainCreateInfoKHR *info, const VkAllocationCallbacks *a, VkSwapchainKHR *out)
{
	VkSwapchainCreateInfoKHR real = *info;
	latencySwapChain = false;
	real.pNext = Strip(info->pNext, [](const VkBaseOutStructure *s) {
		if (s->sType != VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV)
			return false;
		return latencySwapChain = ((const VkSwapchainLatencyCreateInfoNV *)s)->latencyModeEnable, true;
	});
	Note("swap chain");
	return createSwapChain(device, &real, a, out);
}

VkResult VKAPI_PTR Submit(VkQueue queue, uint32_t count, const VkSubmitInfo2 *info, VkFence fence)
{
	VkSubmitInfo2 real = *info;
	u64 frame = 0;
	real.pNext = Strip(info->pNext, [&](const VkBaseOutStructure *s) {
		if (s->sType != VK_STRUCTURE_TYPE_LATENCY_SUBMISSION_PRESENT_ID_NV)
			return false;
		return frame = ((const VkLatencySubmissionPresentIdNV *)s)->presentID, true;
	});
	Note("submit", frame);
	return submit(queue, count, &real, fence);
}

VkResult VKAPI_PTR Present(VkQueue queue, const VkPresentInfoKHR *info)
{
	VkPresentInfoKHR real = *info;
	u64 frame = 0;
	real.pNext = Strip(info->pNext, [&](const VkBaseOutStructure *s) {
		if (s->sType != VK_STRUCTURE_TYPE_PRESENT_ID_KHR)
			return false;
		CHECK(((const VkPresentIdKHR *)s)->swapchainCount == 1, "one present id for the one swap chain");
		return frame = ((const VkPresentIdKHR *)s)->pPresentIds[0], true;
	});
	Note("present", frame);
	return present(queue, &real);
}

VkResult VKAPI_PTR SleepMode(VkDevice, VkSwapchainKHR swapchain, const VkLatencySleepModeInfoNV *info)
{
	CHECK(swapchain == gfxVk.swap.swapchain, "the sleep mode of another swap chain");
	Note("mode", (info->lowLatencyMode ? 1 : 0) + (info->lowLatencyBoost ? 2 : 0), info->minimumIntervalUs);
	return VK_SUCCESS;
}

VkResult VKAPI_PTR Sleep(VkDevice device, VkSwapchainKHR swapchain, const VkLatencySleepInfoNV *info)
{
	CHECK(swapchain == gfxVk.swap.swapchain, "a sleep on another swap chain");
	Note("sleep");
	if (!answers)
		return VK_SUCCESS;
	VkSemaphoreSignalInfo signal = {VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO};
	signal.semaphore = info->signalSemaphore;
	signal.value = info->value;
	return ((PFN_vkSignalSemaphore)getDevice(device, "vkSignalSemaphore"))(device, &signal);
}

void VKAPI_PTR Marker(VkDevice, VkSwapchainKHR swapchain, const VkSetLatencyMarkerInfoNV *info)
{
	static const char *const names[] = {"simulation", "simulated", "submitting", "submitted", "presenting", "presented", "input"};
	CHECK(swapchain == gfxVk.swap.swapchain && info->marker <= 6, "a marker on another swap chain, or an odd one");
	Note(names[info->marker], info->presentID);
}

void VKAPI_PTR Timings(VkDevice, VkSwapchainKHR, VkGetLatencyMarkerInfoNV *info)
{
	info->timingCount = std::min(info->timingCount, (uint32_t)timings.size());
	std::copy(timings.begin(), timings.begin() + info->timingCount, info->pTimings);
}

void VKAPI_PTR AntiLag(VkDevice, const AmdAntiLagData *data)
{
	const AmdAntiLagPresentationInfo *info = data->pPresentationInfo;
	if (data->mode != AMD_ANTI_LAG_ON)
		return Note("anti-lag off", data->mode, info != nullptr);
	CHECK(info && (int)info->sType == AMD_STRUCTURE_ANTI_LAG_PRESENTATION_INFO && (int)data->sType == AMD_STRUCTURE_ANTI_LAG_DATA, "its structures");
	Note(info->stage == AMD_ANTI_LAG_STAGE_INPUT ? "anti-lag input" : "anti-lag present", info->frameIndex, data->maxFPS);
}

template <typename F>
PFN_vkVoidFunction Instead(F own, F *real, PFN_vkVoidFunction found)
{
	*real = (F)found;
	return (PFN_vkVoidFunction)own;
}

PFN_vkVoidFunction VKAPI_PTR DeviceProc(VkDevice device, const char *name)
{
	const std::string n = name;
	if (nvidia && n == "vkSetLatencySleepModeNV")
		return (PFN_vkVoidFunction)SleepMode;
	if (nvidia && n == "vkLatencySleepNV")
		return (PFN_vkVoidFunction)Sleep;
	if (nvidia && n == "vkSetLatencyMarkerNV")
		return (PFN_vkVoidFunction)Marker;
	if (nvidia && n == "vkGetLatencyTimingsNV")
		return (PFN_vkVoidFunction)Timings;
	if (amd && n == "vkAntiLagUpdateAMD")
		return (PFN_vkVoidFunction)AntiLag;
	const PFN_vkVoidFunction found = getDevice(device, name);
	if (n == "vkCreateSwapchainKHR")
		return Instead(CreateSwapChain, &createSwapChain, found);
	if (n == "vkQueueSubmit2")
		return Instead(Submit, &submit, found);
	if (n == "vkQueuePresentKHR")
		return Instead(Present, &present, found);
	return found;
}

PFN_vkVoidFunction VKAPI_PTR InstanceProc(VkInstance instance, const char *name)
{
	const std::string n = name;
	const PFN_vkVoidFunction found = getInstance(instance, name);
	if (n == "vkEnumerateDeviceExtensionProperties")
		return Instead(Enumerate, &enumerate, found);
	if (n == "vkGetPhysicalDeviceFeatures2")
		return Instead(Features, &features, found);
	if (n == "vkCreateDevice")
		return Instead(CreateDevice, &createDevice, found);
	if (n == "vkGetDeviceProcAddr")
		return Instead(DeviceProc, &getDevice, found);
	return found;
}

PFN_vkGetInstanceProcAddr StandIn(PFN_vkGetInstanceProcAddr real)
{
	getInstance = real;
	return InstanceProc;
}

}  // namespace fake

static bool Start(bool nvidia, bool amd)
{
	fake::nvidia = nvidia;
	fake::amd = amd;
	fake::calls.clear();
	GfxVkInitParms parms = {};
	parms.validation = true;
	parms.surfaceExtension = "VK_EXT_headless_surface";
	parms.width = 64;
	parms.height = 48;
	const bool started = GfxVk_Init(&parms);
	CHECK(started, "init: %s", gfxVk.error);
	return started;
}

static void Expect(const char *what, const std::vector<std::string> &expected)
{
	CHECK(fake::calls == expected, "%s", what);
	if (fake::calls != expected)
		for (size_t i = 0; i < std::max(fake::calls.size(), expected.size()); i++)
			printf("  %-28s | %s\n", i < fake::calls.size() ? fake::calls[i].c_str() : "-", i < expected.size() ? expected[i].c_str() : "-");
	fake::calls.clear();
}

// One of the game's frames, as engine/r_latency.cpp and the render thread call. `drawn` 0: the frame's own number.
static void Frame(u64 frame, bool flush = false, bool shown = true, u64 drawn = 0)
{
	GfxVkLatency_Sleep(frame);
	GfxVkLatency_Mark(frame, VK_LATENCY_MARKER_SIMULATION_START_NV);
	GfxVkLatency_Mark(frame, VK_LATENCY_MARKER_INPUT_SAMPLE_NV);
	GfxVkLatency_Mark(frame, VK_LATENCY_MARKER_SIMULATION_END_NV);
	gfxVkLatency.drawn = drawn ? drawn : frame;
	VkCommandBuffer cmd = GfxVk_BeginFrame();
	if (flush)
		cmd = GfxVk_Flush();
	GfxDevice device;
	device.Begin(cmd);
	GfxVkImage *image;
	if (shown)
	{
		CHECK(GfxVk_AcquireBackBuffer(&image) && image, "no image: %s", gfxVk.error);
		const float black[4] = {};
		device.ClearColor(image, black);
	}
	device.End();
	CHECK(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);
	CHECK(gfxVkLatency.drawn == 0, "a number left for the next frame");
}

static u64 s_latched[4], s_given[4];
static int s_latches, s_gives, s_presenting;
static u64 s_position;

static double Clock()
{
	static double now;
	return now += 1.0;
}

int main()
{
	hostStandIn = fake::StandIn;

	// ---- neither vendor's: nothing is asked for, and nothing but the built-in mode is there
	if (!Start(false, false))
		return 1;
	CHECK(fake::extensions.empty() && !fake::latencySwapChain && GfxVkLatency_Has(GFXVK_LATENCY_OFF) && GfxVkLatency_Has(GFXVK_LATENCY_BUILT_IN)
		&& !GfxVkLatency_Has(GFXVK_LATENCY_REFLEX) && !GfxVkLatency_Has(GFXVK_LATENCY_REFLEX_BOOST) && !GfxVkLatency_Has(GFXVK_LATENCY_ANTI_LAG)
		&& !GfxVkLatency_Has(GFXVK_LATENCY_MODES), "neither: only the built-in mode");
	GfxVkLatency_SetMode(GFXVK_LATENCY_REFLEX, 333);
	CHECK(gfxVkLatency.mode == GFXVK_LATENCY_OFF, "a mode the GPU doesn't have was set");
	GfxVkLatency_SetMode(GFXVK_LATENCY_BUILT_IN, 333);
	gfxVkLatency.now = Clock;
	gfxVkLatency.latch = [](u64 frame) { if (s_latches < 4) s_latched[s_latches++] = frame; };
	gfxVkLatency.submitted = [](u64 frame, u64 position) {
		CHECK(gfxVkLatency.waited > 0, "the waits for a frame slot and an image weren't measured");
		if (s_gives < 4)
			s_given[s_gives++] = frame;
		s_position = position;
	};
	gfxVkLatency.presenting = [](bool returned) { s_presenting = s_presenting * 10 + (returned ? 2 : 1); };
	fake::calls.clear();
	Frame(5);
	Frame(6, true);           // given to the GPU in two parts: one frame all the same
	Frame(7, false, false);   // and one that isn't shown
	Expect("the built-in mode asks nothing of the driver", {"submit 0 0", "present 0 0", "submit 0 0", "submit 0 0", "present 0 0", "submit 0 0"});
	CHECK(s_latches == 3 && s_latched[0] == 5 && s_latched[1] == 6 && s_latched[2] == 7, "the late latch is called once a frame, with its number");
	CHECK(s_gives == 3 && s_given[0] == 5 && s_given[1] == 6 && s_given[2] == 7 && s_presenting == 1212, "submissions and presents are told");
	CHECK(GfxVk_WaitFor(s_position) && GfxVk_Reached(s_position), "the position told is the frame's end");
	GfxVk_Shutdown();
	CHECK(gfxVkLatency.latch && gfxVkLatency.now && gfxVkLatency.submitted && !gfxVkLatency.presented, "what the caller set stays, the rest goes");
	gfxVkLatency = {};

	// ---- an NVIDIA driver without present ids can't be asked for Reflex
	fake::noPresentId = true;
	if (!Start(true, false))
		return 1;
	CHECK(fake::extensions.empty() && !GfxVkLatency_Has(GFXVK_LATENCY_REFLEX), "Reflex without present ids");
	GfxVk_Shutdown();
	fake::noPresentId = false;

	// ---- Reflex
	if (!Start(true, false))
		return 1;
	CHECK((fake::extensions == std::vector<std::string>{VK_NV_LOW_LATENCY_2_EXTENSION_NAME, VK_KHR_PRESENT_ID_EXTENSION_NAME}) && fake::presentIdFeature
		&& fake::latencySwapChain && GfxVkLatency_Has(GFXVK_LATENCY_REFLEX) && GfxVkLatency_Has(GFXVK_LATENCY_REFLEX_BOOST)
		&& !GfxVkLatency_Has(GFXVK_LATENCY_ANTI_LAG), "Reflex: its extensions, the present ids, a swap chain made for it");
	fake::calls.clear();
	Frame(1);
	Expect("Reflex off: only the numbers", {"submit 1 0", "present 1 0"});
	GfxVkLatency_SetMode(GFXVK_LATENCY_REFLEX, 333);
	GfxVkLatency_SetMode(GFXVK_LATENCY_REFLEX, 333);
	Frame(2);
	const std::vector<std::string> second = {"mode 1 3003", "sleep 0 0", "simulation 2 0", "input 2 0", "simulated 2 0", "submitting 2 0", "submit 2 0",
		"submitted 2 0", "presenting 2 0", "present 2 0", "presented 2 0"};
	Expect("Reflex, a frame", second);
	Frame(3, true);
	Expect("a frame in two submissions", {"sleep 0 0", "simulation 3 0", "input 3 0", "simulated 3 0", "submitting 3 0", "submit 3 0", "submit 3 0",
		"submitted 3 0", "presenting 3 0", "present 3 0", "presented 3 0"});
	GfxVkLatency_SetMode(GFXVK_LATENCY_REFLEX_BOOST, 333);
	GfxVkLatency_SetMode(GFXVK_LATENCY_REFLEX_BOOST, 0);  // com_maxfps 0
	Expect("boost, and the frame cap taken off", {"mode 3 3003", "mode 3 0"});
	CHECK(GfxVk_ResizeSwapChain(80, 60, false), "resize: %s", gfxVk.error);
	CHECK(fake::latencySwapChain, "the new swap chain isn't made for it");
	Expect("a new swap chain is put in the mode", {"swap chain 0 0", "mode 3 0"});
	Frame(4, false, true, 3);
	Expect("a frame drawn again goes without a number", {"sleep 0 0", "simulation 4 0", "input 4 0", "simulated 4 0", "submit 0 0", "present 0 0"});
	Frame(5, false, false);
	Expect("a frame that isn't shown", {"sleep 0 0", "simulation 5 0", "input 5 0", "simulated 5 0", "submitting 5 0", "submit 5 0", "submitted 5 0"});

	CHECK(GfxVkLatency_Report() == 0, "a report of nothing");
	const auto timing = [](u64 input, u64 simulation, u64 end) {
		VkLatencyTimingsFrameReportNV t = {VK_STRUCTURE_TYPE_LATENCY_TIMINGS_FRAME_REPORT_NV};
		t.inputSampleTimeUs = input;
		t.simStartTimeUs = simulation;
		t.gpuRenderEndTimeUs = end;
		return t;
	};
	fake::timings = {timing(1000, 900, 8000), timing(0, 11000, 20000), timing(21000, 20900, 0), timing(0, 0, 5000)};
	CHECK(GfxVkLatency_Report() == 8000, "Reflex's report: %f", GfxVkLatency_Report());

	fake::answers = false;
	const auto before = std::chrono::steady_clock::now();
	CHECK(!GfxVkLatency_Sleep(6), "a driver that never answers decided");
	const double waited = std::chrono::duration<double>(std::chrono::steady_clock::now() - before).count();
	CHECK(waited > 0.09 && waited < 5, "a driver that never answers holds the game for %f s", waited);
	fake::answers = true;
	CHECK(GfxVkLatency_Sleep(7), "and it goes on when it answers again");
	fake::calls.clear();
	GfxVkLatency_SetMode(GFXVK_LATENCY_OFF, 333);
	Frame(8);
	Expect("off again", {"mode 0 0", "submit 8 0", "present 8 0"});
	CHECK(!GfxVkLatency_Report(), "a report while Reflex is off");
	GfxVk_Shutdown();
	gfxVkLatency = {};

	// ---- Anti-Lag 2
	if (!Start(false, true))
		return 1;
	CHECK(fake::extensions == std::vector<std::string>{"VK_AMD_anti_lag"} && fake::antiLagFeature && !fake::latencySwapChain
		&& GfxVkLatency_Has(GFXVK_LATENCY_ANTI_LAG) && !GfxVkLatency_Has(GFXVK_LATENCY_REFLEX), "Anti-Lag 2: its extension and feature");
	fake::calls.clear();
	GfxVkLatency_SetMode(GFXVK_LATENCY_ANTI_LAG, 333);
	Frame(1);
	Expect("Anti-Lag 2, a frame", {"anti-lag input 1 333", "submit 0 0", "anti-lag present 1 333", "present 0 0"});
	GfxVkLatency_SetMode(GFXVK_LATENCY_ANTI_LAG, 0);
	Frame(2, false, true, 1);
	Expect("a frame drawn again, without a cap", {"anti-lag input 2 0", "submit 0 0", "present 0 0"});
	GfxVkLatency_SetMode(GFXVK_LATENCY_BUILT_IN, 0);
	Frame(3);
	Expect("switched off once", {"anti-lag off 2 0", "submit 0 0", "present 0 0"});
	GfxVk_Shutdown();

	printf("latency driver: %d failure(s)\n", s_failures);
	return s_failures != 0;
}
