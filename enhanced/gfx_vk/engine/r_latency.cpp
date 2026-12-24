// The low latency modes around MW3's frame (P0048; docs/vulkan.md "Low latency"): where the frame waits, whose wait it is,
// the built-in mode's clockwork (enhanced/frame_pacer.h), and what is measured. After black-ops-2-decomp's r_latency.cpp.
//
// The original's frame reads the keys (Com_EventLoop), then waits in the middle of CG_DrawActiveFrame for the GPU and the frame
// cap (R_SyncGpu), then reads the mouse: by the time the frame is drawn, a key is older than the mouse by the whole wait, and
// one pressed during it waits for the next frame (B0058). Here the frame waits first of all, from a call hook in Com_Frame, and
// everything it reads after that is fresh: the keys, the clock, and the mouse, which it still reads as late as ever.
// It waits for, in this order:
// 1. the engine's own limits: how many frames may be on their way to the GPU, and the render thread's hand-over free, which
//    the original finds out after the input (Sys_IsRendererReady in R_IssueRenderCommandsBegin);
// 2. the vendor's mode (vk_latency.h), which is told the frame cap: the driver caps;
// 3. the frame cap: after a vendor's mode it only sees to it that a driver without one of its own doesn't run past it;
// 4. the built-in mode: the moment this frame would reach the GPU just as it runs out of work.

#include <windows.h>

#include <string.h>

#include "engine.h"
#include "r_latency.h"
#include "vk_platform.h"
#include "enhanced/clock.h"
#include "enhanced/frame_latency.h"
#include "enhanced/frame_pacer.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/rb_backend.h"
#include "qcommon/common.h"
#include "qcommon/dvar.h"
#include "universal/q_shared.h"

extern int com_frameTime;                // Com_Frame's time of the last frame, in milliseconds
extern struct GfxBackEndData *volatile smpData;  // the frame handed over that the render thread hasn't taken
extern HANDLE data_144B91410;            // set when something R_ProcessWorkerCmdsWithTimeout may wait for has happened

static const dvar_t *r_lowLatency;
static const dvar_t *r_lowLatencyLog;

static const char *const s_modeNames[GFXVK_LATENCY_MODES] = {"off", "built-in", "NVIDIA Reflex", "NVIDIA Reflex + Boost",
	"AMD Anti-Lag 2"};

enum { FRAMES = 16 };  // remembered: more than are ever on their way

struct SubmittedFrame
{
	u64 frame;     // 0: not one of the game's
	u64 position;  // in the GPU's work (GfxVk_Reached)
};

// The render thread tells of submissions, a thread of its own of the frames the GPU has finished; the main thread asks.
static struct
{
	bool running;
	GfxVkMutex lock;               // everything up to `text`
	FramePacer pacer;
	SubmittedFrame queue[FRAMES];
	u64 queued, finished;          // counts
	double start[FRAMES];          // by frame number: when it could begin
	double input[FRAMES];          // when it read the mouse; 0: hasn't
	double submitted[FRAMES];
	double takenAt;
	bool drawing;                  // between Vk_LatencyTaken and Vk_LatencyDone
	bool given;                    // and the GPU was given the frame
	bool counted;                  // the pacer was told of the hand-over of the frame being built
	// measured since the text was last made: input to submission, input to the GPU's finish
	double toSubmit, toFinish, longest;
	int submits, finishes, frames;

	u64 frame;                     // the main thread's
	u64 handed[8];                 // the numbers of the frames handed over, by the engine's count of them
	double waits;                  // the main thread's waits at the start of frames, since the text was last made
	double textAt;
	char text[128];
	HANDLE wake, thread;
	volatile bool stop;
	u32 reported;                  // the mode the log was last told
} s_latency;

static double Now()
{
	return (double)Sys_Microseconds();
}

u64 R_LatencyFrame()
{
	return s_latency.frame;
}

double R_LatencyInputTime(u64 frame)
{
	GfxVkPlatform_Lock(&s_latency.lock);
	const double at = frame && frame + FRAMES > s_latency.frame ? s_latency.input[frame % FRAMES] : 0;
	GfxVkPlatform_Unlock(&s_latency.lock);
	return at;
}

// ---- the frames the GPU finishes -----------------------------------------------------------------------------------
static void Submitted(u64 frame, u64 position)  // the render thread
{
	const double now = Now();
	GfxVkPlatform_Lock(&s_latency.lock);
	const bool known = frame && s_latency.drawing;
	s_latency.pacer.Submitted(now, known ? now - s_latency.takenAt - gfxVkLatency.waited : 0);
	s_latency.queue[s_latency.queued++ % FRAMES] = {frame, position};
	if (frame && s_latency.input[frame % FRAMES] > 0)
	{
		s_latency.toSubmit += now - s_latency.input[frame % FRAMES];
		s_latency.submits++;
	}
	s_latency.given = true;
	GfxVkPlatform_Unlock(&s_latency.lock);
	SetEvent(s_latency.wake);
}

static void Presenting(bool returned)  // the render thread
{
	const double now = Now();
	GfxVkPlatform_Lock(&s_latency.lock);
	if (returned)
		s_latency.pacer.PresentReturned(now);
	else
		s_latency.pacer.PresentStarts(now);
	GfxVkPlatform_Unlock(&s_latency.lock);
}

static DWORD WINAPI WatchFinished(void *)
{
	while (!s_latency.stop)
	{
		GfxVkPlatform_Lock(&s_latency.lock);
		if (s_latency.queued - s_latency.finished > FRAMES)
			s_latency.finished = s_latency.queued - FRAMES;  // never: the renderer keeps fewer on their way
		const bool any = s_latency.finished != s_latency.queued;
		const SubmittedFrame next = s_latency.queue[s_latency.finished % FRAMES];
		GfxVkPlatform_Unlock(&s_latency.lock);
		if (!any)
		{
			WaitForSingleObject(s_latency.wake, 100);
			continue;
		}
		VkSemaphoreWaitInfo wait = {VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
		wait.semaphoreCount = 1;
		wait.pSemaphores = &gfxVk.timeline;
		const uint64_t position = next.position;
		wait.pValues = &position;
		const VkResult result = vk.WaitSemaphores(gfxVk.device, &wait, 100000000);  // 100 ms, then look at `stop` again
		if (result == VK_TIMEOUT)
			continue;
		if (result != VK_SUCCESS)
			return 0;  // the GPU is lost: the render thread ends the game with the reason
		const double now = Now();
		GfxVkPlatform_Lock(&s_latency.lock);
		s_latency.pacer.Finished(now);
		s_latency.finished++;
		if (next.frame && s_latency.input[next.frame % FRAMES] > 0)
		{
			const double took = now - s_latency.input[next.frame % FRAMES];
			s_latency.toFinish += took;
			s_latency.longest = took > s_latency.longest ? took : s_latency.longest;
			s_latency.finishes++;
		}
		GfxVkPlatform_Unlock(&s_latency.lock);
		SetEvent(data_144B91410);  // the main thread may be waiting for just this frame, in steps of a millisecond
	}
	return 0;
}

// ---- the main thread's waits ---------------------------------------------------------------------------------------
static int s_framesAhead;  // that may be on their way to the GPU when the next one starts

// R_ProcessWorkerCmdsWithTimeout's test. R_FinishGpuSync's, and the hand-over free.
static int ReadyForFrame()
{
	sub_1401E04D0();
	return Sys_IsRendererReady2() && !smpData && g_frontEndSwapFrame - g_gpuSwapFrame <= s_framesAhead;
}

static double NextStart(double now)
{
	GfxVkPlatform_Lock(&s_latency.lock);
	const double start = s_latency.pacer.NextStart(now);
	GfxVkPlatform_Unlock(&s_latency.lock);
	return start;
}

static double s_giveUp;

static int PaceCoarsely()
{
	const double now = Now();
	return now >= s_giveUp || NextStart(now) - now < 2000.0;  // the wait inside lasts up to a millisecond
}

// Until the pacer's moment, which moves as frames finish: asked again at least every half millisecond.
static void Pace()
{
	s_giveUp = Now() + 1000000.0;  // no frame waits longer than this, whatever the pacer says
	R_ProcessWorkerCmdsWithTimeout(PaceCoarsely, 1);
	LARGE_INTEGER frequency;
	QueryPerformanceFrequency(&frequency);
	for (;;)
	{
		const double now = Now();
		const double wait = NextStart(now) - now;
		if (wait <= 0.0 || now >= s_giveUp)
			return;
		R_SleepTicks((long long)((wait < 1000.0 ? wait : 1000.0) * (double)frequency.QuadPart / 1000000.0));
	}
}

// r_lowLatency as a mode this GPU has. Automatic is the vendor's own where there is one; so is asking for one the GPU doesn't
// have (a config from another machine).
static u32 WantedMode()
{
	const int wanted = r_lowLatency ? r_lowLatency->current.integer : 0;
	if (wanted >= 0 && GfxVkLatency_Has((u32)wanted))
		return (u32)wanted;
	return GfxVkLatency_Has(GFXVK_LATENCY_REFLEX) ? GFXVK_LATENCY_REFLEX
		: GfxVkLatency_Has(GFXVK_LATENCY_ANTI_LAG) ? GFXVK_LATENCY_ANTI_LAG : GFXVK_LATENCY_BUILT_IN;
}

static bool Running()
{
	if (s_latency.running)
		return true;
	if (!r_lowLatency || !dx.device || VkRenderer_Device() != dx.device || !gfxVk.hasSwapChain)
		return false;  // Direct3D draws, or nothing does yet
	s_latency.pacer = {};
	s_latency.queued = s_latency.finished = 0;
	s_latency.drawing = s_latency.counted = false;
	s_latency.reported = ~0u;
	s_latency.stop = false;
	s_latency.wake = CreateEventA(nullptr, FALSE, FALSE, nullptr);
	s_latency.running = true;
	gfxVkLatency.now = Now;
	gfxVkLatency.presenting = Presenting;
	gfxVkLatency.submitted = Submitted;
	s_latency.thread = CreateThread(nullptr, 0, WatchFinished, nullptr, 0, nullptr);
	if (s_latency.thread)
		SetThreadPriority(s_latency.thread, 2);  // THREAD_PRIORITY_HIGHEST: it mostly sleeps, and times what woke it
	return true;
}

static void MakeText(double now);

void R_LatencyFrameStart()
{
	if (!Running())
		return;
	const double began = Now();
	const u64 frame = ++s_latency.frame;
	const u32 mode = WantedMode();
	const int maxFps = R_MaxFps();
	GfxVkLatency_SetMode(mode, maxFps > 0 ? (u32)maxFps : 0);
	if (mode != s_latency.reported)
	{
		char line[64] = "low latency mode: ";
		strcat(line, s_modeNames[mode]);
		GfxVkPlatform_Log(line);
		s_latency.reported = mode;
	}

	MakeText(began);

	// The engine starts a frame when the GPU is at most one behind. A mode that keeps the queue short needs no such limit (the
	// built-in one once it knows how long frames take), which costs frames when the game, the render thread and the GPU each take a good part of the frame's time.
	const int beginTime = (int)Sys_Milliseconds();
	GfxVkPlatform_Lock(&s_latency.lock);
	const bool paces = mode != GFXVK_LATENCY_BUILT_IN || s_latency.pacer.Knows();
	GfxVkPlatform_Unlock(&s_latency.lock);
	s_framesAhead = mode != GFXVK_LATENCY_OFF && paces ? 2 : 1;
	R_ProcessWorkerCmdsWithTimeout(ReadyForFrame, 1);

	if (mode >= GFXVK_LATENCY_REFLEX)
		GfxVkLatency_Sleep(frame);

	// Com_Frame's cap in whole milliseconds, which it works out next from the same clock: nothing is left of it then
	int least = maxFps > 0 ? 1000 / maxFps : 1;
	least = least > 0 ? least : 1;
	const int now = (int)Sys_Milliseconds();
	int wait = com_frameTime + least - now;
	wait = wait < 0 ? 0 : wait > least ? least : wait;
	if (mode == GFXVK_LATENCY_OFF)
	{
		// the original's own pacing (R_SyncGpu)
		sub_1401E04D0();
		if (g_frontEndSwapFrame != g_gpuSwapFrame)
		{
			int since = beginTime - (g_beginSmpFrameTimeValid ? g_beginSmpFrameTime : g_prevBeginSmpFrameTime);
			since = since > 12 ? 12 : since;
			const int pacing = since - (now - g_renderCompleteTime);
			wait = wait < pacing ? pacing : wait;
		}
	}
	g_waitRendererTime = now + wait;
	R_WaitForFrameCap();
	if (mode == GFXVK_LATENCY_BUILT_IN)
		Pace();

	const double start = Now();
	GfxVkPlatform_Lock(&s_latency.lock);
	s_latency.start[frame % FRAMES] = start;
	s_latency.input[frame % FRAMES] = 0;
	s_latency.counted = false;
	s_latency.frames++;
	GfxVkPlatform_Unlock(&s_latency.lock);
	s_latency.waits += start - began;
	GfxVkLatency_Mark(frame, VK_LATENCY_MARKER_SIMULATION_START_NV);
	r_frameSynced = true;
}

void R_LatencyInputRead()
{
	if (!s_latency.running || !s_latency.frame)
		return;
	const u64 frame = s_latency.frame;
	GfxVkPlatform_Lock(&s_latency.lock);
	const bool first = s_latency.input[frame % FRAMES] == 0;
	if (first)
		s_latency.input[frame % FRAMES] = Now();
	GfxVkPlatform_Unlock(&s_latency.lock);
	if (first)
		GfxVkLatency_Mark(frame, VK_LATENCY_MARKER_INPUT_SAMPLE_NV);
}

// ---- the frame's way -----------------------------------------------------------------------------------------------
void Vk_LatencyHandsOver()
{
	if (!s_latency.running)
		return;
	const double now = Now();
	GfxVkPlatform_Lock(&s_latency.lock);
	// a loading screen hands over several pictures in one of the game's frames
	s_latency.pacer.HandedOver(s_latency.counted ? 0 : now - s_latency.start[s_latency.frame % FRAMES]);
	const bool first = !s_latency.counted;
	s_latency.counted = true;
	GfxVkPlatform_Unlock(&s_latency.lock);
	if (first)
		GfxVkLatency_Mark(s_latency.frame, VK_LATENCY_MARKER_SIMULATION_END_NV);
}

void Vk_LatencyHandedOver(int swapFrame)
{
	__atomic_store_n(&s_latency.handed[swapFrame & 7], s_latency.frame, __ATOMIC_RELEASE);
}

void Vk_LatencyTaken(int swapFrame)
{
	if (!s_latency.running)
		return;
	const double now = Now();
	// a number that was presented already goes no further (GfxVkLatency_BeforeSubmit)
	gfxVkLatency.drawn = __atomic_load_n(&s_latency.handed[swapFrame & 7], __ATOMIC_ACQUIRE);
	GfxVkPlatform_Lock(&s_latency.lock);
	s_latency.takenAt = now;
	s_latency.drawing = true;
	s_latency.given = false;
	s_latency.pacer.Taken(now);
	GfxVkPlatform_Unlock(&s_latency.lock);
	SetEvent(data_144B91410);  // the hand-over is free again
}

void Vk_LatencyDone()
{
	if (!s_latency.running)
		return;
	GfxVkPlatform_Lock(&s_latency.lock);
	if (s_latency.drawing && !s_latency.given)
		s_latency.pacer.Dropped();  // a frame the front end gave up
	s_latency.drawing = false;
	GfxVkPlatform_Unlock(&s_latency.lock);
}

// ---- the player's view of it ---------------------------------------------------------------------------------------
static void Append(char *out, size_t size, const char *text)
{
	I_strncat(out, (int)size, text);
}

static void AppendMs(char *out, size_t size, double microseconds)
{
	const unsigned int hundredths = microseconds > 0 && microseconds < 1e8 ? (unsigned int)(microseconds / 10.0 + 0.5) : 0;
	char digits[16];
	int at = sizeof(digits);
	digits[--at] = 0;
	unsigned int left = hundredths;
	for (int i = 0; i < 3 || left; i++, left /= 10)
	{
		if (i == 2)
			digits[--at] = '.';
		digits[--at] = (char)('0' + left % 10);
	}
	Append(out, size, digits + at);
	Append(out, size, " ms");
}

static void MakeText(double now)
{
	const bool log = r_lowLatencyLog && r_lowLatencyLog->current.enabled;
	const double since = now - s_latency.textAt;
	if (since < (log ? 1000000.0 : 250000.0))
		return;
	GfxVkPlatform_Lock(&s_latency.lock);
	const double toFinish = s_latency.finishes ? s_latency.toFinish / s_latency.finishes : 0;
	const double toSubmit = s_latency.submits ? s_latency.toSubmit / s_latency.submits : 0;
	const double longest = s_latency.longest;
	const int frames = s_latency.frames;
	const FramePacer pacer = s_latency.pacer;
	s_latency.toFinish = s_latency.toSubmit = s_latency.longest = 0;
	s_latency.finishes = s_latency.submits = s_latency.frames = 0;
	GfxVkPlatform_Unlock(&s_latency.lock);
	const double waits = s_latency.waits;
	const bool first = s_latency.textAt == 0;
	s_latency.waits = 0;
	s_latency.textAt = now;
	if (first || !toFinish)
	{
		s_latency.text[0] = 0;
		return;
	}
	char *text = s_latency.text;
	const size_t size = sizeof(s_latency.text);
	strcpy(text, "input to GPU done ");
	AppendMs(text, size, toFinish);
	Append(text, size, "  ");
	Append(text, size, s_modeNames[gfxVkLatency.mode]);
	const double report = GfxVkLatency_Report();
	if (report > 0)
	{
		Append(text, size, ", says ");
		AppendMs(text, size, report);
	}
	if (!log || !frames)
		return;
	char line[256];
	strcpy(line, "latency: ");
	Append(line, sizeof(line), text);
	const struct { const char *name; double value; } more[] = {{", longest ", longest}, {", input to submission ", toSubmit},
		{"; frame ", since / frames}, {", waited at its start ", waits / frames}, {", main thread ", pacer.front.average},
		{", render thread ", pacer.back.average}, {", GPU ", pacer.gpu.average}, {", present ", pacer.present.average}};
	for (const auto &part : more)
	{
		Append(line, sizeof(line), part.name);
		AppendMs(line, sizeof(line), part.value);
	}
	GfxVkPlatform_Log(line);
}

bool R_LatencyText(char *text, int size)
{
	if (!s_latency.running || !s_latency.text[0] || size <= 0)
		return false;
	text[0] = 0;
	Append(text, (size_t)size, s_latency.text);
	return true;
}

// ---- starting and stopping -----------------------------------------------------------------------------------------
void Vk_RegisterLatencyDvars()
{
	r_lowLatency = Dvar_RegisterInt("r_lowLatency", -1, -1, GFXVK_LATENCY_MODES - 1, DVAR_ARCHIVE,
		"Keep frames from waiting in the GPU's queue: -1 the best this GPU has, 0 off, 1 built-in (any GPU), 2 NVIDIA Reflex, "
		"3 NVIDIA Reflex + Boost, 4 AMD Anti-Lag 2");
	r_lowLatencyLog = Dvar_RegisterBool("r_lowLatencyLog", false, DVAR_ARCHIVE,
		"Write what the low latency modes measure to the debug output once a second");
}

void Vk_ShutdownLatency()
{
	if (!s_latency.running)
		return;
	s_latency.stop = true;
	SetEvent(s_latency.wake);
	if (s_latency.thread)
	{
		WaitForSingleObject(s_latency.thread, 0xFFFFFFFF);  // a tenth of a second at most
		CloseHandle(s_latency.thread);
	}
	gfxVkLatency.now = nullptr;
	gfxVkLatency.presenting = nullptr;
	gfxVkLatency.submitted = nullptr;
	s_latency.running = false;
	CloseHandle(s_latency.wake);
	s_latency.thread = s_latency.wake = nullptr;
	s_latency.text[0] = 0;
}
