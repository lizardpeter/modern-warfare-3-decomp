// sources: r_latency.cpp
// The low latency modes in the game's frame (engine/r_latency.cpp, P0048): a frame's waits, in their order and all before its
// input; the mode as the setting asks and the GPU has; a frame's number from the main thread to the render thread; the
// built-in mode's clockwork on a game played by the test. Everything runs on the test's own clock: the engine's functions, the
// GPU and Windows' waits are the test's, and the thread that watches the GPU runs only while the test waits for it.
#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <string.h>

#include "check.h"
#include "enhanced/frame_latency.h"
#include "gfx_d3d/r_init.h"
#include "qcommon/dvar.h"
#include "r_latency.h"

// ---- the engine's globals and functions r_latency.cpp uses -----------------------------------------------------------
volatile int g_frontEndSwapFrame, g_gpuSwapFrame;
int g_waitRendererTime, g_beginSmpFrameTime, g_beginSmpFrameTimeValid, g_prevBeginSmpFrameTime, g_renderCompleteTime, com_frameTime;
struct GfxBackEndData;
GfxBackEndData *volatile smpData;
HANDLE data_144B91410 = (HANDLE)0x410;
DxGlobals dx;
bool r_frameSynced;

static double s_now = 5e6;             // microseconds
static std::vector<std::string> s_calls;
static int s_maxFps = 333;
static int s_waitCount;                // g_renderWaitCount
static double s_deadline;              // the cadence's
static dvar_t s_mode, s_log;
static std::string s_logged;

long long Sys_Microseconds() { return (long long)s_now; }
unsigned int Sys_Milliseconds() { return (unsigned int)(s_now / 1000); }
int R_MaxFps() { return s_maxFps; }
int Sys_IsRendererReady2() { return s_waitCount < 2; }
IDirect3DDevice9 *VkRenderer_Device() { return (IDirect3DDevice9 *)0x99; }
void I_strncat(char *dest, int size, const char *src) { strncat(dest, src, size - strlen(dest) - 1); }

const dvar_t *Dvar_RegisterInt(const char *name, int value, int min, int max, unsigned int flags, const char *)
{
	CHECK(!strcmp(name, "r_lowLatency") && value == -1 && min == -1 && max == 4 && flags & DVAR_ARCHIVE, "r_lowLatency: automatic, kept in the config");
	s_mode.current.integer = value;
	return &s_mode;
}
const dvar_t *Dvar_RegisterBool(const char *, bool value, unsigned int, const char *)
{
	s_log.current.enabled = value;
	return &s_log;
}

// ---- the game the test plays ---------------------------------------------------------------------------------------
struct Event { double at; int kind; u64 value; };
enum { TAKEN, SENT, FINISHED, PRESENTED };
static std::vector<Event> s_events;    // to come, in order

// ---- the watching thread, one of the two running at a time -----------------------------------------------------------
static std::mutex s_baton;
static std::condition_variable s_turn;
static bool s_watcherRuns, s_watcherGone = true;
static u64 s_reached;
static std::thread s_watcher;
static LPTHREAD_START_ROUTINE s_procedure;

static void WatcherWaits()  // on the watcher: the test goes on until it gives the turn back
{
	std::unique_lock<std::mutex> lock(s_baton);
	s_watcherRuns = false;
	s_turn.notify_all();
	s_turn.wait(lock, [] { return s_watcherRuns; });
}

static void WatcherLooks()  // on the test: the watcher runs until it waits again
{
	std::unique_lock<std::mutex> lock(s_baton);
	if (s_watcherGone)
		return;
	s_watcherRuns = true;
	s_turn.notify_all();
	s_turn.wait(lock, [] { return !s_watcherRuns; });
}

static VkResult VKAPI_PTR WaitSemaphores(VkDevice, const VkSemaphoreWaitInfo *info, uint64_t)
{
	if (s_reached >= info->pValues[0])
		return VK_SUCCESS;
	WatcherWaits();
	return s_reached >= info->pValues[0] ? VK_SUCCESS : VK_TIMEOUT;
}

extern "C" {
HANDLE __stdcall CreateEventA(void *, int, int, const char *) { return (HANDLE)0x500; }
int __stdcall SetEvent(HANDLE event)
{
	CHECK(event == (HANDLE)0x500 || event == data_144B91410, "another event");
	return 1;
}
DWORD WINAPI WaitForSingleObject(HANDLE object, DWORD)
{
	if (object == (HANDLE)0x500)
		WatcherWaits();
	else
	{
		while (!s_watcherGone)
			WatcherLooks();
		s_watcher.join();
	}
	return 0;
}
HANDLE WINAPI CreateThread(void *, __SIZE_TYPE__, LPTHREAD_START_ROUTINE procedure, void *, DWORD, DWORD *)
{
	s_procedure = procedure;
	s_watcherGone = s_watcherRuns = false;
	s_watcher = std::thread([] {
		WatcherWaits();
		s_procedure(nullptr);
		std::unique_lock<std::mutex> lock(s_baton);
		s_watcherGone = true;
		s_watcherRuns = false;
		s_turn.notify_all();
	});
	return (HANDLE)0x700;
}
int __stdcall SetThreadPriority(HANDLE, int) { return 1; }
int __stdcall CloseHandle(HANDLE) { return 1; }
int __stdcall QueryPerformanceFrequency(LARGE_INTEGER *frequency) { frequency->QuadPart = 1000000; return 1; }
}

static u64 s_drawn[8];  // the numbers the render thread's frames had
static int s_drawnCount;

// Time goes on to `to`; what the render thread and the GPU do until then happens when it does.
static void Advance(double to)
{
	std::stable_sort(s_events.begin(), s_events.end(), [](const Event &a, const Event &b) { return a.at < b.at; });
	while (!s_events.empty() && s_events.front().at <= to)
	{
		const Event e = s_events.front();
		s_events.erase(s_events.begin());
		s_now = std::max(s_now, e.at);
		if (e.kind == TAKEN)
		{
			smpData = nullptr;
			Vk_LatencyTaken((int)e.value);
			if (s_drawnCount < 8)
				s_drawn[s_drawnCount++] = gfxVkLatency.drawn;
		}
		else if (e.kind == SENT)
		{
			s_waitCount--;
			gfxVkLatency.submitted(gfxVkLatency.drawn, e.value);
			gfxVkLatency.presenting(false);
			WatcherLooks();
		}
		else if (e.kind == FINISHED)
		{
			s_reached = e.value;
			g_gpuSwapFrame = (int)e.value;
			WatcherLooks();
		}
		else
		{
			gfxVkLatency.presenting(true);
			Vk_LatencyDone();
		}
	}
	s_now = std::max(s_now, to);
}

void sub_1401E04D0() {}
void R_ProcessWorkerCmdsWithTimeout(int (*finished)(), int)
{
	const double began = s_now;
	while (!finished())
	{
		Advance(s_now + 100);
		if (s_now - began > 1e6)
		{
			CHECK(false, "a wait that never ends");
			return;
		}
	}
	s_calls.push_back("worker commands");
}
void R_WaitForFrameCap()
{
	s_calls.push_back("frame cap");
	Advance(std::max(s_deadline, g_waitRendererTime * 1000.0));
	const double period = s_maxFps ? 1e6 / s_maxFps : 0;
	s_deadline = s_now - s_deadline < period ? s_deadline + period : s_now + period;
}
void R_SleepTicks(long long ticks) { Advance(s_now + (ticks > 1 ? ticks : 1)); }

// ---- the vendor's driver -------------------------------------------------------------------------------------------
static double s_driverHolds;
static u32 s_toldInterval;
static VkResult VKAPI_PTR SleepMode(VkDevice, VkSwapchainKHR, const VkLatencySleepModeInfoNV *info)
{
	s_toldInterval = info->minimumIntervalUs;
	return VK_SUCCESS;
}
static VkResult VKAPI_PTR DriverSleep(VkDevice, VkSwapchainKHR, const VkLatencySleepInfoNV *)
{
	s_calls.push_back("driver");
	Advance(s_now + s_driverHolds);
	return VK_ERROR_OUT_OF_HOST_MEMORY;  // no semaphore to wait for here
}
static void VKAPI_PTR DriverMark(VkDevice, VkSwapchainKHR, const VkSetLatencyMarkerInfoNV *info)
{
	s_calls.push_back("marker " + std::to_string((int)info->marker) + " of " + std::to_string(info->presentID));
}

struct Load { double front, tail, back, gpu, present; };
struct Result { double latency, period; };

// `count` frames of the game, as Com_Frame and the render thread go through them (tests/vulkan/engine/test_pacer.cpp has the
// same on the pacer alone).
static Result Play(int count, const Load &load)
{
	double renderFree = s_now, gpuFree = s_now, latency = 0, first = 0;
	int measured = 0;
	for (int i = 0; i < count; i++)
	{
		r_frameSynced = false;
		R_LatencyFrameStart();
		CHECK(r_frameSynced, "the engine's own wait in the middle of the frame is left on");
		CHECK(!smpData && s_waitCount < 2, "the hand-over isn't free when the input is read");
		CHECK(g_frontEndSwapFrame - g_gpuSwapFrame <= (gfxVkLatency.mode ? 2 : 1), "the GPU is %d frames behind", g_frontEndSwapFrame - g_gpuSwapFrame);
		const int least = s_maxFps ? std::max(1000 / s_maxFps, 1) : 1;
		CHECK((int)Sys_Milliseconds() - com_frameTime >= least, "Com_Frame has a wait left after the input");
		com_frameTime = (int)Sys_Milliseconds();
		const double input = s_now;
		R_LatencyInputRead();
		CHECK(R_LatencyInputTime(R_LatencyFrame()) == (double)(long long)input, "when the frame read its input");
		Advance(s_now + load.front);
		Vk_LatencyHandsOver();
		CHECK(!smpData, "the frame waits for the hand-over after its input");
		const int swapFrame = ++g_frontEndSwapFrame;
		Vk_LatencyHandedOver(swapFrame);
		smpData = (GfxBackEndData *)0x1;
		s_waitCount++;
		const double taken = std::max(s_now, renderFree), sent = std::max(taken + load.back, s_now + load.tail);
		gpuFree = std::max(sent, gpuFree) + load.gpu;
		renderFree = sent + 40 + load.present;
		s_events.push_back({taken, TAKEN, (u64)swapFrame});
		s_events.push_back({sent, SENT, (u64)swapFrame});
		s_events.push_back({renderFree, PRESENTED, 0});
		s_events.push_back({gpuFree, FINISHED, (u64)swapFrame});
		Advance(s_now + load.tail);
		if (i == count / 2)
			first = gpuFree;
		if (i > count / 2)
		{
			latency += gpuFree - input;
			measured++;
		}
	}
	return {latency / measured, (gpuFree - first) / measured};
}

static void Settle()
{
	Advance(s_now + 100000);
	CHECK(s_events.empty() && g_gpuSwapFrame == g_frontEndSwapFrame, "the game didn't settle");
	s_calls.clear();
}

int main()
{
	vk.WaitSemaphores = WaitSemaphores;
	// Direct3D, or no renderer yet: nothing happens
	R_LatencyFrameStart();
	Vk_RegisterLatencyDvars();
	R_LatencyFrameStart();
	R_LatencyInputRead();
	Vk_LatencyHandsOver();
	Vk_LatencyTaken(0);
	Vk_LatencyDone();
	char text[128];
	CHECK(!r_frameSynced && s_calls.empty() && !R_LatencyFrame() && !R_LatencyText(text, sizeof(text)), "without Vulkan the frame is the original's");
	dx.device = VkRenderer_Device();
	R_LatencyFrameStart();
	CHECK(!r_frameSynced, "a renderer without a swap chain has nothing to pace");
	gfxVk.hasSwapChain = true;

	// the built-in mode by default, and the frame rate and latency it gives against mode 0
	const Load gpuBound = {600, 200, 700, 5000, 0}, cpuBound = {1500, 200, 1500, 600, 0};
	s_maxFps = 0;
	const Result paced = Play(400, gpuBound);
	CHECK(gfxVkLatency.mode == GFXVK_LATENCY_BUILT_IN, "automatic, on a GPU without the vendors' modes");
	CHECK(s_drawnCount == 8, "the render thread drew");
	for (int i = 1; i < s_drawnCount; i++)
		CHECK(s_drawn[i] == s_drawn[i - 1] + 1 && s_drawn[i], "the frames' numbers on the render thread: %llu after %llu", s_drawn[i], s_drawn[i - 1]);
	CHECK(R_LatencyText(text, sizeof(text)) && !strncmp(text, "input to GPU done ", 18) && strstr(text, " ms  built-in"), "the player's text: %s", text);
	const double shown = atof(text + 18) * 1000;
	CHECK(shown > paced.latency * 0.97 && shown < paced.latency * 1.03, "it says %f, and it is %f", shown, paced.latency);
	Settle();
	s_mode.current.integer = 0;
	const Result engine = Play(400, gpuBound);
	CHECK(gfxVkLatency.mode == GFXVK_LATENCY_OFF, "off");
	printf("the GPU the limit: mode 0 %.0f us at %.0f us a frame, mode 1 %.0f us at %.0f us a frame\n", engine.latency, engine.period, paced.latency, paced.period);
	CHECK(paced.latency < engine.latency * 0.8 && paced.period < engine.period * 1.02, "the built-in mode's gain");
	Settle();
	const Result engineCpu = Play(400, cpuBound);
	Settle();
	s_mode.current.integer = 1;
	const Result pacedCpu = Play(400, cpuBound);
	printf("the CPU the limit: mode 0 %.0f us at %.0f us a frame, mode 1 %.0f us at %.0f us a frame\n", engineCpu.latency, engineCpu.period, pacedCpu.latency, pacedCpu.period);
	CHECK(pacedCpu.latency < engineCpu.latency * 1.02 && pacedCpu.period < engineCpu.period * 1.02, "nothing lost when the CPU is the limit");
	Settle();
	s_maxFps = 100;
	const Result capped = Play(200, gpuBound);
	CHECK(capped.period > 9990 && capped.period < 10010 && capped.latency < 6400, "at the frame cap: %f us at %f", capped.latency, capped.period);
	Settle();

	// presents that hold the render thread longer than the main thread takes: the hand-over isn't free for a while (B0061)
	s_maxFps = 0;
	for (int mode = 0; mode < 2; mode++)
	{
		s_mode.current.integer = mode;
		const Result held = Play(200, {600, 200, 700, 1000, 4000});
		CHECK(held.period < 4800 && held.latency < (mode ? 3500 : 8000), "presents that take long, mode %d: %f us at %f", mode, held.latency, held.period);
		printf("presents that take long: mode %d %.0f us at %.0f us a frame\n", mode, held.latency, held.period);
		Settle();
	}
	// the main thread, the render thread and the GPU each busy for as long: the engine's limit costs frames, the mode's doesn't
	Result even[2];
	for (int mode = 0; mode < 2; mode++)
	{
		s_mode.current.integer = mode;
		even[mode] = Play(400, {1800, 100, 1800, 1800, 0});
		Settle();
	}
	printf("all three the limit: mode 0 %.0f us at %.0f us a frame, mode 1 %.0f us at %.0f us a frame\n", even[0].latency, even[0].period, even[1].latency, even[1].period);
	CHECK(even[1].period < even[0].period * 0.8, "the engine's limit is left on");
	s_maxFps = 100;

	// a frame is dropped by the front end: the render thread is done with it and gave the GPU nothing; the next ones go on
	Vk_LatencyHandsOver();
	Vk_LatencyHandedOver(++g_frontEndSwapFrame);
	Vk_LatencyTaken(g_frontEndSwapFrame);
	Vk_LatencyDone();
	g_gpuSwapFrame = g_frontEndSwapFrame;
	const Result after = Play(200, gpuBound);
	CHECK(after.period < 10010 && after.latency < 6400, "after a dropped frame: %f us at %f", after.latency, after.period);
	Settle();

	// a mode the GPU doesn't have is automatic; the vendor's mode: the driver first, told of the cap, then the cap
	s_mode.current.integer = 4;
	Play(1, gpuBound);
	CHECK(gfxVkLatency.mode == GFXVK_LATENCY_BUILT_IN, "Anti-Lag 2 on another GPU");
	Settle();
	gfxVkLatency.reflex = gfxVkLatency.swapChain = true;
	gfxVkLatency.SetLatencySleepModeNV = SleepMode;
	gfxVkLatency.LatencySleepNV = DriverSleep;
	gfxVkLatency.SetLatencyMarkerNV = DriverMark;
	s_maxFps = 333;
	Play(1, gpuBound);
	const u64 frame = R_LatencyFrame();
	CHECK(gfxVkLatency.mode == GFXVK_LATENCY_REFLEX && s_toldInterval == 3003, "Reflex where the GPU has it, told the cap: %u", s_toldInterval);
	const std::vector<std::string> expected = {"worker commands", "driver", "frame cap", "marker 0 of " + std::to_string(frame),
		"marker 6 of " + std::to_string(frame), "marker 1 of " + std::to_string(frame)};
	CHECK(s_calls == expected, "the order of Reflex's frame");
	for (size_t i = 0; s_calls != expected && i < s_calls.size(); i++)
		printf("  %s\n", s_calls[i].c_str());
	// one that never holds a frame back
	s_maxFps = 0;
	Settle();
	Play(20, gpuBound);
	s_maxFps = 333;
	// a driver that caps: ours, behind it, adds nothing
	Settle();
	Play(20, {300, 100, 300, 300, 0});
	double before = s_now;
	s_driverHolds = 4000;
	Play(50, {300, 100, 300, 300, 0});
	CHECK((s_now - before) / 50 < 4000 + 400 + 5, "two caps fight: %f us a frame", (s_now - before) / 50);
	s_mode.current.integer = 3;
	s_maxFps = 0;
	Play(1, gpuBound);
	CHECK(gfxVkLatency.mode == GFXVK_LATENCY_REFLEX_BOOST && s_toldInterval == 0, "changed while the game runs");
	Settle();

	Vk_ShutdownLatency();
	CHECK(s_watcherGone && !gfxVkLatency.submitted && !gfxVkLatency.presenting && !gfxVkLatency.now, "it stops with the renderer");
	dx.device = nullptr;
	r_frameSynced = false;
	R_LatencyFrameStart();
	CHECK(!r_frameSynced, "and stays stopped");
	printf("latency frame: %d failure(s)\n", s_failures);
	fflush(stdout);
	return s_failures != 0;
}
