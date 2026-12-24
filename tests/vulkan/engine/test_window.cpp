// sources: window.cpp vk_frame.cpp vk_copies.cpp
// Full screen (window.cpp, vk_present.cpp) on a stand-in for Windows and for a driver with VK_EXT_full_screen_exclusive: the
// real driver's swap chains on a headless surface, with the extension's functions, the surface's losses and the answers of the
// presentation engine made here. What is checked: who has the monitor when, in which mode, on which thread the driver is asked,
// and that frames are shown again after every loss.
#include <stdarg.h>

#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

#include "textures.h"
#include "qcommon/dvar.h"
#include "vk_present.h"
#include "window.h"
#include "vk_latency.h"

// ---- Windows -----------------------------------------------------------------------------------------------
struct Screen
{
	RECT area;
	unsigned int width, height, hz;          // now
	unsigned int ownWidth, ownHeight, ownHz;  // the desktop's
	bool refuses;                            // any mode but the desktop's
};
static Screen s_screens[2] = {{{0, 0, 1920, 1080}, 1920, 1080, 60, 1920, 1080, 60, false},
	{{1920, 0, 1920 + 2560, 1440}, 2560, 1440, 240, 2560, 1440, 240, false}};
static HWND const GAME = (HWND)0x1000, OTHER = (HWND)0x2000;
static HWND s_front;
static bool s_iconic, s_hidden, s_topmost;
static RECT s_window;
static DWORD s_now = 1000;
static std::thread::id s_main;
static int s_modeSwitches, s_minimised;

static HMONITOR Handle(int screen) { return (HMONITOR)(size_t)(screen + 1); }
static Screen *At(HMONITOR monitor) { return &s_screens[(size_t)monitor - 1]; }
static void OnMain(const char *what) { CHECK(std::this_thread::get_id() == s_main, "%s off the window's thread", what); }

static int ScreenAt(int x, int y)
{
	for (int i = 0; i < 2; i++)
		if (x >= s_screens[i].area.left && x < s_screens[i].area.right && y >= s_screens[i].area.top && y < s_screens[i].area.bottom)
			return i;
	return 0;
}

extern "C" HMONITOR MonitorFromPoint(POINT p, DWORD) { return Handle(ScreenAt(p.x, p.y)); }
extern "C" HMONITOR MonitorFromWindow(HWND, DWORD) { return Handle(ScreenAt(s_window.left, s_window.top)); }
extern "C" BOOL GetMonitorInfoA(HMONITOR monitor, LPMONITORINFO info)
{
	info->rcMonitor = At(monitor)->area;
	if (info->cbSize > sizeof(MONITORINFO))
		snprintf((char *)info + sizeof(MONITORINFO), 32, "\\\\.\\DISPLAY%d", (int)(size_t)monitor);
	return 1;
}
static Screen *Named(const char *device) { return &s_screens[device[strlen(device) - 1] - '1']; }
struct DevMode;
extern "C" BOOL EnumDisplaySettingsA(const char *device, DWORD mode, DevMode *out)
{
	CHECK(mode == 0xFFFFFFFF, "a mode by number");
	unsigned int *words = (unsigned int *)((char *)out + 0x68);
	const Screen *screen = Named(device);
	words[1] = screen->width;
	words[2] = screen->height;
	words[4] = screen->hz;
	return 1;
}
extern "C" long ChangeDisplaySettingsExA(const char *device, DevMode *mode, HWND, DWORD flags, void *)
{
	Screen *screen = Named(device);
	const unsigned int *words = (unsigned int *)((char *)mode + 0x68);
	if (!mode)
	{
		screen->width = screen->ownWidth;
		screen->height = screen->ownHeight;
		screen->hz = screen->ownHz;
	}
	else
	{
		CHECK(flags == 4, "a mode that would be saved");
		if (screen->refuses)
			return -2;  // DISP_CHANGE_BADMODE
		screen->width = words[1];
		screen->height = words[2];
		screen->hz = words[4];
	}
	screen->area.right = screen->area.left + (int)screen->width;
	screen->area.bottom = screen->area.top + (int)screen->height;
	s_modeSwitches++;
	return 0;
}
extern "C" BOOL SetWindowPos(HWND, HWND after, int x, int y, int width, int height, UINT)
{
	OnMain("SetWindowPos");
	s_topmost = after == (HWND)-1;
	s_window = {x, y, x + width, y + height};
	return 1;
}
extern "C" BOOL SetForegroundWindow(HWND hwnd) { s_front = hwnd; return 1; }
extern "C" HWND GetForegroundWindow() { return s_front; }
extern "C" BOOL IsIconic(HWND) { return s_iconic; }
extern "C" BOOL ShowWindow(HWND, int command)
{
	OnMain("ShowWindow");
	s_iconic = command == 7;
	s_minimised += s_iconic;
	return 1;
}
extern "C" BOOL ShowWindowAsync(HWND, int command) { s_hidden = command == 0; return 1; }
extern "C" DWORD GetTickCount() { return s_now; }
bool Sys_IsMainThread() { return std::this_thread::get_id() == s_main; }

// The settings
static dvar_t s_places[2];
dvar_t *Dvar_FindMalleableVar(const char *name) { return &s_places[name[4] == 'y']; }
int Dvar_GetInt(const char *name) { return s_places[name[4] == 'y'].current.integer; }
void Dvar_SetInt(const dvar_t *dvar, int value) { const_cast<dvar_t *>(dvar)->current.integer = value; }
int Com_sprintf(char *dest, int size, const char *format, ...)
{
	va_list args;
	va_start(args, format);
	const int n = vsnprintf(dest, size, format, args);
	va_end(args);
	return n;
}

// Events, and messages one thread sends the window's: the sender waits for the answer
static std::mutex s_mutex;
static std::condition_variable s_changed;
struct Event { bool set; };
static int s_sent, s_answered;
extern "C" DWORD WaitForSingleObject(HANDLE event, DWORD)
{
	std::unique_lock<std::mutex> lock(s_mutex);
	s_changed.wait(lock, [&] { return ((Event *)event)->set; });
	((Event *)event)->set = false;
	return 0;
}
extern "C" DWORD MsgWaitForMultipleObjects(DWORD count, const HANDLE *events, BOOL, DWORD, DWORD mask)
{
	CHECK(count == 1 && mask & 0x40, "a wait that sent messages don't end");
	std::unique_lock<std::mutex> lock(s_mutex);
	s_changed.wait(lock, [&] { return ((Event *)events[0])->set || s_sent != s_answered; });
	if (s_sent != s_answered)
		return 1;
	((Event *)events[0])->set = false;
	return 0;
}
extern "C" BOOL PeekMessageA(MSG *, HWND, UINT, UINT, UINT flags)
{
	OnMain("PeekMessageA");
	CHECK(flags == 0x400000, "input taken from the game's own loop");  // PM_NOREMOVE | PM_QS_SENDMESSAGE
	std::lock_guard<std::mutex> lock(s_mutex);
	s_answered = s_sent;
	s_changed.notify_all();
	return 0;
}
static void SendToWindow()
{
	std::unique_lock<std::mutex> lock(s_mutex);
	const int mine = ++s_sent;
	s_changed.notify_all();
	s_changed.wait(lock, [&] { return s_answered >= mine; });
}

// ---- the driver --------------------------------------------------------------------------------------------
static bool s_hasExclusive;       // the extension
static bool s_supported = true;   // for this monitor
static bool s_refusesChain;       // a swap chain made for it
static int s_acquireFails;        // so many tries to take the monitor
static int s_held;                // monitors taken
static int s_acquires, s_releases, s_chains, s_exclusiveChains, s_surfaces, s_shown;
static void *s_monitor;           // the last swap chain's
static VkSwapchainKHR s_chain;
static VkResult s_acquireAnswer, s_presentAnswer, s_capsAnswer;
static int s_noSurface;           // so many new surfaces are refused
static bool s_presentSends;       // presenting sends the window a message

struct Chain  // VkSurfaceFullScreenExclusiveInfoEXT, VkSurfaceFullScreenExclusiveWin32InfoEXT
{
	VkStructureType sType;
	const Chain *pNext;
	union { int mode; void *monitor; };
};
static const Chain *Exclusive(const void *next)
{
	for (const Chain *c = (const Chain *)next; c; c = c->pNext)
		if (c->sType == 1000255000)
			return c;
	return nullptr;
}

static PFN_vkGetInstanceProcAddr s_getInstance;
static PFN_vkGetDeviceProcAddr s_getDevice;
static PFN_vkEnumerateDeviceExtensionProperties s_enumerate;
static PFN_vkCreateDevice s_createDevice;
static PFN_vkCreateSwapchainKHR s_createChain;
static PFN_vkAcquireNextImageKHR s_acquireImage;
static PFN_vkQueuePresentKHR s_present;
static PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR s_caps;
static PFN_vkGetPhysicalDeviceSurfaceCapabilities2KHR s_caps2;
static PFN_vkCreateHeadlessSurfaceEXT s_createSurface;

// NVIDIA's low latency extension beside it (vk_latency.cpp): only what both ask of the same calls. Its calls that name a swap
// chain must name the one there is, and every swap chain must be made for it, whatever becomes of the other request.
static bool s_reflex;
static int s_latencyChains, s_latencyCalls;
static PFN_vkGetPhysicalDeviceFeatures2 s_features;
static PFN_vkQueueSubmit2 s_submit;
static bool IsLatency(VkStructureType type)
{
	return type == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR || type == VK_STRUCTURE_TYPE_SWAPCHAIN_LATENCY_CREATE_INFO_NV
		|| type == VK_STRUCTURE_TYPE_LATENCY_SUBMISSION_PRESENT_ID_NV || type == VK_STRUCTURE_TYPE_PRESENT_ID_KHR;
}
static const void *Without(const void *chain, int *found = nullptr)  // at the front, where it is put
{
	const VkBaseInStructure *at = (const VkBaseInStructure *)chain;
	for (; at && IsLatency(at->sType); at = at->pNext)
		if (found)
			++*found;
	return at;
}
static void VKAPI_PTR Features(VkPhysicalDevice gpu, VkPhysicalDeviceFeatures2 *out)
{
	VkBaseOutStructure *first = (VkBaseOutStructure *)out->pNext;
	if (first && first->sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR)
		((VkPhysicalDevicePresentIdFeaturesKHR *)first)->presentId = s_reflex;
	else
		s_features(gpu, out);
}
static VkResult VKAPI_PTR Submit(VkQueue queue, uint32_t count, const VkSubmitInfo2 *submits, VkFence fence)
{
	CHECK(count == 1, "%u submissions at once", count);
	VkSubmitInfo2 plain = submits[0];
	plain.pNext = Without(plain.pNext);
	return s_submit(queue, count, &plain, fence);
}
static VkResult LatencyCall(VkSwapchainKHR chain)
{
	CHECK(chain && chain == s_chain, "a low latency call for a swap chain that is gone");
	s_latencyCalls++;
	return VK_SUCCESS;
}
static VkResult VKAPI_PTR SleepMode(VkDevice, VkSwapchainKHR chain, const VkLatencySleepModeInfoNV *) { return LatencyCall(chain); }
static VkResult VKAPI_PTR LatencySleep(VkDevice device, VkSwapchainKHR chain, const VkLatencySleepInfoNV *info)
{
	VkSemaphoreSignalInfo signal = {VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO};
	signal.semaphore = info->signalSemaphore;
	signal.value = info->value;
	LatencyCall(chain);
	return ((PFN_vkSignalSemaphore)s_getDevice(device, "vkSignalSemaphore"))(device, &signal);
}
static void VKAPI_PTR Marker(VkDevice, VkSwapchainKHR chain, const VkSetLatencyMarkerInfoNV *) { LatencyCall(chain); }
static void VKAPI_PTR Timings(VkDevice, VkSwapchainKHR chain, VkGetLatencyMarkerInfoNV *) { LatencyCall(chain); }

static VkResult VKAPI_PTR Enumerate(VkPhysicalDevice gpu, const char *layer, uint32_t *count, VkExtensionProperties *out)
{
	const uint32_t room = *count;
	const VkResult result = s_enumerate(gpu, layer, count, out);
	if (s_hasExclusive && out && *count < room)
		strcpy(out[(*count)++].extensionName, "VK_EXT_full_screen_exclusive");
	if (s_reflex && out && *count + 1 < room)
	{
		strcpy(out[(*count)++].extensionName, VK_NV_LOW_LATENCY_2_EXTENSION_NAME);
		strcpy(out[(*count)++].extensionName, VK_KHR_PRESENT_ID_EXTENSION_NAME);
	}
	return result;
}
static VkResult VKAPI_PTR CreateDevice(VkPhysicalDevice gpu, const VkDeviceCreateInfo *info, const VkAllocationCallbacks *a, VkDevice *out)
{
	std::vector<const char *> names;
	bool asked = false;
	for (u32 i = 0; i < info->enabledExtensionCount; i++)
	{
		const bool ours = !strcmp(info->ppEnabledExtensionNames[i], "VK_EXT_full_screen_exclusive");
		asked |= ours;
		if (!ours && (!s_reflex || (strcmp(info->ppEnabledExtensionNames[i], VK_NV_LOW_LATENCY_2_EXTENSION_NAME)
			&& strcmp(info->ppEnabledExtensionNames[i], VK_KHR_PRESENT_ID_EXTENSION_NAME))))
			names.push_back(info->ppEnabledExtensionNames[i]);
	}
	CHECK(asked == s_hasExclusive, "the extension is asked for where it is");
	VkDeviceCreateInfo real = *info;
	real.enabledExtensionCount = (u32)names.size();
	real.ppEnabledExtensionNames = names.data();
	if (s_reflex)
		real.pNext = Without(real.pNext);
	return s_createDevice(gpu, &real, a, out);
}
static VkResult VKAPI_PTR Take(VkDevice, VkSwapchainKHR chain)
{
	OnMain("vkAcquireFullScreenExclusiveModeEXT");
	CHECK(chain == s_chain && s_monitor, "the monitor taken for a swap chain not made for it");
	CHECK(!s_held, "taken twice");
	s_acquires++;
	if (s_acquireFails)
	{
		s_acquireFails--;
		return VK_ERROR_INITIALIZATION_FAILED;
	}
	s_held++;
	return VK_SUCCESS;
}
static VkResult VKAPI_PTR Give(VkDevice, VkSwapchainKHR chain)
{
	OnMain("vkReleaseFullScreenExclusiveModeEXT");
	CHECK(chain == s_chain && s_held == 1, "given back without having it");
	s_releases++;
	s_held--;
	return VK_SUCCESS;
}
static VkResult VKAPI_PTR CreateChain(VkDevice device, const VkSwapchainCreateInfoKHR *info, const VkAllocationCallbacks *a, VkSwapchainKHR *out)
{
	int latency = 0;
	const Chain *exclusive = Exclusive(Without(info->pNext, &latency));
	CHECK(latency == s_reflex, "a swap chain made without the low latency mode");
	s_latencyChains += latency;
	CHECK(!s_held, "a swap chain made while the monitor is held for another");
	if (exclusive)
	{
		OnMain("an exclusive swap chain");
		CHECK(exclusive->mode == 3 && exclusive->pNext && exclusive->pNext->sType == 1000255001, "the chain");
		if (s_refusesChain)
			return VK_ERROR_INITIALIZATION_FAILED;
	}
	VkSwapchainCreateInfoKHR plain = *info;
	plain.pNext = nullptr;
	plain.presentMode = VK_PRESENT_MODE_FIFO_KHR;  // which every surface has
	s_chains++;
	s_exclusiveChains += exclusive != nullptr;
	s_monitor = exclusive ? exclusive->pNext->monitor : nullptr;
	const VkResult result = s_createChain(device, &plain, a, out);
	s_chain = *out;
	return result;
}
static VkResult Once(VkResult *answer)
{
	const VkResult result = *answer;
	*answer = VK_SUCCESS;
	if (result == VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT)
		s_held = 0;
	return result;
}
static VkResult VKAPI_PTR AcquireImage(VkDevice device, VkSwapchainKHR chain, uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t *index)
{
	CHECK(timeout != ~0ull, "a wait without an end");
	const VkResult answer = Once(&s_acquireAnswer);
	return answer != VK_SUCCESS ? answer : s_acquireImage(device, chain, timeout, semaphore, fence, index);
}
static VkResult VKAPI_PTR Present(VkQueue queue, const VkPresentInfoKHR *info)
{
	if (s_presentSends)
		SendToWindow();
	VkPresentInfoKHR plain = *info;
	if (s_reflex)
		plain.pNext = Without(plain.pNext);
	const VkResult result = s_present(queue, &plain), answer = Once(&s_presentAnswer);
	s_shown += answer == VK_SUCCESS;
	return answer != VK_SUCCESS ? answer : result;
}
static void Area(VkSurfaceCapabilitiesKHR *caps)
{
	caps->currentExtent = {(u32)(s_window.right - s_window.left), (u32)(s_window.bottom - s_window.top)};
	if (s_iconic)
		caps->currentExtent = caps->minImageExtent = caps->maxImageExtent = {0, 0};
}
static VkResult VKAPI_PTR Caps(VkPhysicalDevice gpu, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR *caps)
{
	const VkResult result = s_caps(gpu, surface, caps), answer = Once(&s_capsAnswer);
	Area(caps);
	return answer != VK_SUCCESS ? answer : result;
}
static VkResult VKAPI_PTR Caps2(VkPhysicalDevice gpu, const VkPhysicalDeviceSurfaceInfo2KHR *info, VkSurfaceCapabilities2KHR *out)
{
	CHECK(Exclusive(info->pNext), "asked without the monitor");
	struct Supported { VkStructureType sType; void *pNext; VkBool32 supported; } *supported = (Supported *)out->pNext;
	CHECK(supported && supported->sType == 1000255002, "whether it is supported isn't asked");
	supported->supported = s_supported;
	VkPhysicalDeviceSurfaceInfo2KHR plain = *info;
	plain.pNext = nullptr;
	out->pNext = nullptr;
	const VkResult result = s_caps2(gpu, &plain, out);
	out->pNext = supported;
	Area(&out->surfaceCapabilities);
	return result;
}
static VkResult VKAPI_PTR Modes2(VkPhysicalDevice, const VkPhysicalDeviceSurfaceInfo2KHR *info, uint32_t *count, VkPresentModeKHR *modes)
{
	CHECK(Exclusive(info->pNext), "asked without the monitor");
	*count = 2;
	modes[0] = VK_PRESENT_MODE_FIFO_KHR;
	modes[1] = VK_PRESENT_MODE_IMMEDIATE_KHR;
	return VK_SUCCESS;
}
static VkResult VKAPI_PTR CreateSurface(VkInstance instance, const VkHeadlessSurfaceCreateInfoEXT *info, const VkAllocationCallbacks *a, VkSurfaceKHR *out)
{
	if (s_noSurface && s_surfaces)
	{
		s_noSurface--;
		return VK_ERROR_NATIVE_WINDOW_IN_USE_KHR;
	}
	s_surfaces++;
	return s_createSurface(instance, info, a, out);
}

#define WRAP(name, ours, real) \
	if (!strcmp(what, name)) \
	{ \
		real = (decltype(real))found; \
		return (PFN_vkVoidFunction)ours; \
	}
static PFN_vkVoidFunction VKAPI_PTR DeviceFunction(VkDevice device, const char *what)
{
	if (!strcmp(what, "vkAcquireFullScreenExclusiveModeEXT"))
		return (PFN_vkVoidFunction)Take;
	if (!strcmp(what, "vkReleaseFullScreenExclusiveModeEXT"))
		return (PFN_vkVoidFunction)Give;
	const PFN_vkVoidFunction found = s_getDevice(device, what);
	WRAP("vkCreateSwapchainKHR", CreateChain, s_createChain)
	WRAP("vkAcquireNextImageKHR", AcquireImage, s_acquireImage)
	WRAP("vkQueuePresentKHR", Present, s_present)
	if (s_reflex)
	{
		if (!strcmp(what, "vkSetLatencySleepModeNV"))
			return (PFN_vkVoidFunction)SleepMode;
		if (!strcmp(what, "vkLatencySleepNV"))
			return (PFN_vkVoidFunction)LatencySleep;
		if (!strcmp(what, "vkSetLatencyMarkerNV"))
			return (PFN_vkVoidFunction)Marker;
		if (!strcmp(what, "vkGetLatencyTimingsNV"))
			return (PFN_vkVoidFunction)Timings;
		WRAP("vkQueueSubmit2", Submit, s_submit)
	}
	return found;
}
static PFN_vkVoidFunction VKAPI_PTR InstanceFunction(VkInstance instance, const char *what)
{
	if (!strcmp(what, "vkGetPhysicalDeviceSurfacePresentModes2EXT"))
		return (PFN_vkVoidFunction)Modes2;
	const PFN_vkVoidFunction found = s_getInstance(instance, what);
	WRAP("vkGetDeviceProcAddr", DeviceFunction, s_getDevice)
	WRAP("vkEnumerateDeviceExtensionProperties", Enumerate, s_enumerate)
	WRAP("vkCreateDevice", CreateDevice, s_createDevice)
	WRAP("vkGetPhysicalDeviceFeatures2", Features, s_features)
	WRAP("vkGetPhysicalDeviceSurfaceCapabilitiesKHR", Caps, s_caps)
	WRAP("vkGetPhysicalDeviceSurfaceCapabilities2KHR", Caps2, s_caps2)
	WRAP("vkCreateHeadlessSurfaceEXT", CreateSurface, s_createSurface)
	return found;
}
extern PFN_vkGetInstanceProcAddr (*hostStandIn)(PFN_vkGetInstanceProcAddr real);
static PFN_vkGetInstanceProcAddr Loader(PFN_vkGetInstanceProcAddr real)
{
	s_getInstance = real;
	return InstanceFunction;
}

// ---- the game ----------------------------------------------------------------------------------------------
// A frame drawn and shown by the render thread, with the main thread waiting for it as the game's does.
static Event s_done;
static void Frame()
{
	std::thread render([] {
		VkTargets_SetColor(0, VkRenderer_BackBuffer(), 64, 48);
		VkTargets_Clear(1, nullptr, 0, 0xFF204060, 0, 0, false);
		VkFrame_Present();
		std::lock_guard<std::mutex> lock(s_mutex);
		s_done.set = true;
		s_changed.notify_all();
	});
	VkWindow_Wait(&s_done);
	render.join();
}
// So many of the game's frames, 10 ms apart; how many were shown.
static u64 s_frame;
static int Frames(int count)
{
	const int before = s_shown;
	for (int i = 0; i < count; i++)
	{
		s_now += 10;
		if (s_reflex)
		{
			GfxVkLatency_Sleep(++s_frame);
			GfxVkLatency_Mark(s_frame, VK_LATENCY_MARKER_SIMULATION_START_NV);
			gfxVkLatency.drawn = s_frame;
		}
		VkWindow_KeepPlace(GAME);
		if (VkWindow_NeedsUpdate())
			VkWindow_Update();
		Frame();
	}
	return s_shown - before;
}
static bool OwnMode(int i) { return s_screens[i].width == s_screens[i].ownWidth && s_screens[i].height == s_screens[i].ownHeight && s_screens[i].hz == s_screens[i].ownHz; }
static bool Covers(int i) { return !memcmp(&s_window, &s_screens[i].area, sizeof(RECT)); }

static void Begin(bool exclusive, int screen, unsigned int width, unsigned int height, unsigned int hz)
{
	s_hasExclusive = exclusive;
	s_supported = true;
	s_refusesChain = false;
	s_acquireFails = s_held = s_acquires = s_releases = s_chains = s_exclusiveChains = s_surfaces = s_modeSwitches = s_minimised = 0;
	s_monitor = nullptr;
	s_iconic = s_hidden = s_topmost = false;
	s_places[0].current.integer = s_screens[screen].area.left + 30;
	s_places[1].current.integer = 40;
	int x = -1, y = -1;
	VkWindow_Place(&x, &y);
	CHECK(x == s_screens[screen].area.left && y == s_screens[screen].area.top, "placed at %d, %d", x, y);
	s_window = {x, y, x + (int)width, y + (int)height};
	s_front = OTHER;
	VkRendererParms parms = {};
	parms.window = GAME;
	parms.width = 64;
	parms.height = 48;
	parms.d3dFormat = 0x15;
	parms.fullscreen = true;
	parms.validation = true;
	const char *error = "";
	if (!VkRenderer_Start(&parms, &error))
	{
		printf("FAIL start: %s\n", error);
		exit(1);
	}
	if (s_reflex)
	{
		CHECK(GfxVkLatency_Has(GFXVK_LATENCY_REFLEX), "no Reflex");
		GfxVkLatency_SetMode(GFXVK_LATENCY_REFLEX, 0);
	}
	VkWindow_SetFullscreen(GAME, width, height, hz);
	CHECK(!Frames(0) && OwnMode(screen) && !s_acquires, "the monitor taken before the window is in front");
	Frames(2);
	CHECK(OwnMode(screen) && !s_minimised && !s_acquires, "the monitor taken from the window in front");
	s_front = GAME;
}
static void End()
{
	VkWindow_SetFullscreen(nullptr, 0, 0, 0);
	CHECK(OwnMode(0) && OwnMode(1) && !s_held, "the desktop's mode isn't back");
	VkRenderer_WaitIdle();
	VkRenderer_Stop();
}

static void TestCovering()
{
	Begin(false, 0, 1280, 720, 60);
	CHECK(Frames(3) == 3 && s_screens[0].width == 1280 && Covers(0) && !s_topmost, "without the extension");
	CHECK(s_exclusiveChains == 0, "without the extension: the swap chain");
	// another window in front: the desktop's mode, minimised, nothing shown; and back
	const int x = s_places[0].current.integer;
	s_front = OTHER;
	CHECK(Frames(1) == 0 && OwnMode(0) && s_minimised == 1, "left");
	s_places[0].current.integer = s_places[1].current.integer = -4096;  // what the game notes of a window at -32000
	Frames(1);
	CHECK(s_places[0].current.integer == x && s_places[1].current.integer == 40, "a minimised window's place was kept");
	s_iconic = false;
	s_front = GAME;
	CHECK(Frames(3) == 3 && s_screens[0].width == 1280 && Covers(0), "back");
	End();
	// the desktop's own mode: no switch at all
	Begin(false, 1, 2560, 1440, 240);
	Frames(3);
	s_front = OTHER;
	Frames(2);
	CHECK(!s_modeSwitches && s_minimised == 1, "%d switches to the mode there was", s_modeSwitches);
	End();
	CHECK(!s_modeSwitches, "%d switches in the end", s_modeSwitches);
	// a mode the monitor doesn't take: stretched over it
	s_screens[0].refuses = true;
	Begin(false, 0, 1280, 720, 60);
	CHECK(Frames(3) == 3 && OwnMode(0) && Covers(0), "a refused mode");
	End();
	s_screens[0].refuses = false;
}

static void TestExclusive()
{
	Begin(true, 1, 1920, 1080, 120);
	CHECK(Frames(3) == 3 && s_held == 1 && s_monitor == Handle(1) && s_screens[1].hz == 120 && OwnMode(0) && Covers(1), "taken");
	CHECK(gfxVk.swap.presentMode == VK_PRESENT_MODE_IMMEDIATE_KHR, "the modes there are with the monitor");
	CHECK(s_acquires == 1 && s_chains == 2, "taken in %d tries, %d swap chains", s_acquires, s_chains);
	s_front = OTHER;
	CHECK(Frames(2) == 0 && !s_held && s_releases == 1 && OwnMode(1) && s_iconic, "given back");
	s_iconic = false;
	s_front = GAME;
	CHECK(Frames(2) == 2 && s_held == 1 && s_screens[1].hz == 120, "taken again");
	// the driver takes it away, seen by one call and the other: made again on the window's thread, a few frames later
	for (VkResult *answer : {&s_acquireAnswer, &s_presentAnswer})
	{
		const int chains = s_chains;
		*answer = VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT;
		Frames(1);
		CHECK(!s_held && s_chains == chains, "lost: remade off the window's thread");
		Frames(12);
		CHECK(s_held == 1 && s_chains == chains + 1 && Frames(5) == 5, "lost: %d held, %d swap chains", s_held, s_chains - chains);
	}
	// lost because the player switched: no taking back
	s_presentAnswer = VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT;
	Frames(1);
	s_front = OTHER;
	const int acquires = s_acquires;
	Frames(30);
	CHECK(!s_held && s_acquires == acquires && OwnMode(1) && s_iconic, "lost to another window");
	s_iconic = false;
	s_front = GAME;
	CHECK(Frames(3) == 3 && s_held == 1, "and back from it");
	// moved to the other monitor
	s_window = {100, 100, 200, 200};
	CHECK(Frames(3) == 3 && s_held == 1 && s_monitor == Handle(0) && OwnMode(1) && Covers(0) && s_screens[0].width == 1920, "moved");
	End();
	CHECK(s_releases >= 1, "never given back");
}

static void TestTaking()
{
	// not at the first try: shown as any window until it works
	Begin(true, 0, 1920, 1080, 60);
	s_acquireFails = 3;
	CHECK(Frames(1) == 1 && !s_held, "a first try that fails");
	CHECK(Frames(40) == 40 && s_held == 1 && s_acquires == 4 && s_chains == 2, "%d tries, %d swap chains", s_acquires, s_chains);
	End();
	// never: a window over the monitor, and no more tries until the player comes back to it
	Begin(true, 0, 1920, 1080, 60);
	s_acquireFails = 1000;
	CHECK(Frames(400) == 400 && !s_held && s_acquires == 20 && !s_monitor, "%d tries that fail", s_acquires);
	s_acquireFails = 0;
	Frames(50);
	CHECK(!s_held, "tried on");
	s_front = OTHER;
	Frames(2);
	s_iconic = false;
	s_front = GAME;
	CHECK(Frames(2) == 2 && s_held == 1, "not tried again");
	End();
	for (bool *refusal : {&s_refusesChain, &s_supported})  // the driver won't for this window, or this monitor
	{
		Begin(true, 0, 1920, 1080, 60);
		*refusal = !*refusal;
		CHECK(Frames(30) == 30 && !s_held && !s_acquires && !s_monitor && Covers(0), "refused");
		End();
	}
}

static void TestSurface()
{
	for (bool exclusive : {false, true})
	{
		Begin(exclusive, 0, 1920, 1080, 60);
		Frames(3);
		for (VkResult *answer : {&s_acquireAnswer, &s_presentAnswer, &s_capsAnswer})
		{
			if (answer == &s_capsAnswer)
			{
				if (exclusive)
					continue;
				gfxVk.swap.stale = true;
			}
			const int surfaces = s_surfaces;
			*answer = VK_ERROR_SURFACE_LOST_KHR;
			s_noSurface = 2;
			Frames(40);
			CHECK(s_surfaces == surfaces + 1 && Frames(5) == 5 && s_held == exclusive, "a lost surface (%d): %d new, %d held",
				exclusive, s_surfaces - surfaces, s_held);
		}
		End();
	}
}

static void TestMessages()
{
	// a driver that sends the window a message as it presents, while the main thread waits for the frame
	Begin(true, 0, 1920, 1080, 60);
	s_presentSends = true;
	const int answered = s_answered;
	CHECK(Frames(20) == 20 && s_answered >= answered + 20, "%d answered", s_answered - answered);
	s_presentSends = false;
	// an error's message box: the monitor back and the window gone, from any thread
	std::thread([] { VkWindow_GiveBack(); }).join();
	CHECK(s_hidden && OwnMode(0), "a message box under the game");
	End();
	s_screens[0].ownWidth = 1920;
	Begin(false, 0, 800, 600, 60);
	Frames(2);
	CHECK(s_screens[0].width == 800, "no switch");
	std::thread([] { VkWindow_GiveBack(); }).join();
	CHECK(OwnMode(0), "a message box in the game's mode");
	End();
	// a restart keeps the front if the window had it
	s_front = GAME;
	VkWindow_Ends(GAME);
	s_front = OTHER;
	VkWindow_Made(GAME);
	CHECK(s_front == GAME, "the new window stays behind");
	s_front = OTHER;
	VkWindow_Ends(GAME);
	VkWindow_Made(GAME);
	CHECK(s_front == OTHER, "the front taken from another program");
}

int main()
{
	s_main = std::this_thread::get_id();
	hostStandIn = Loader;
	for (bool reflex : {false, true})
	{
		s_reflex = reflex;
		TestCovering();
		TestExclusive();
		TestTaking();
		TestSurface();
		TestMessages();
	}
	CHECK(s_latencyChains > 20 && s_latencyCalls > 1000, "%d swap chains, %d calls with low latency", s_latencyChains, s_latencyCalls);
	printf("with low latency: %d swap chains, %d calls that name one\n", s_latencyChains, s_latencyCalls);
	printf("window: %d failure(s)\n", s_failures);
	return s_failures != 0;
}
