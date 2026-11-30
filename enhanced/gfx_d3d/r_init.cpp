// enhanced/gfx_d3d/r_init.cpp: the frame cap to the microsecond, waited for precisely (P0022; B0009, B0010).
//
// The original R_SyncGpu (src/gfx_d3d/r_init.cpp) starts every frame with Sleep(1) (B0009): with the game's 1 ms
// timer resolution that is a millisecond or more of nothing on every frame, a cap of a few hundred frames per second
// and a millisecond of input latency. Its frame cap is Com_Frame's whole-millisecond com_maxfps wait (1000 / com_maxfps
// ms: 144 runs at 166 fps, 240 at 250), polled through the render worker queue's 1 ms waits, so each frame can also
// end up a millisecond or more late (B0010). Here, as black-ops-2-decomp's P0006 does for BO2:
// - no Sleep(1);
// - frames start on a cadence of exactly 1 / com_maxfps seconds on the performance counter (the demo recorder's and
//   a slowed timescale's caps as Com_Frame applies them): 144 is 144. A frame that falls more than a frame behind
//   starts the cadence again from now instead of hurrying to catch up;
// - the render worker commands still run while the frame waits, as before, until about 2 ms before the deadline; the
//   rest sleeps on a high-resolution waitable timer and finishes with a short spin, so the wait ends within
//   microseconds of its deadline without keeping a core busy;
// - everything the original waits for still holds: the GPU at most a frame behind, the render thread's pacing, and
//   Com_Frame's millisecond wait, so a frame still lasts until the game's millisecond clock moves (at most 1000 fps).
// Everything else is the original's.
#include <windows.h>

#include "gfx_d3d/r_init.h"
#include "qcommon/common.h"

static long long s_qpcFrequency;  // performance counter ticks per second (0 until the first frame)
static long long s_frameStart;    // the counter when this frame may start (0: now)
static HANDLE s_frameTimer;       // a high-resolution waitable timer, or 0 (then Sleep)

static long long R_Qpc()
{
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	return now.QuadPart;
}

static unsigned long long R_TscDeadline()
{
	return __builtin_ia32_rdtsc() + (unsigned long long)(1.0 / msecPerRawTimerTick);
}

// The frame rate Com_Frame caps at (Store 14026C2D0): the demo recorder's while it records, com_maxfps otherwise, and
// a slowed timescale's (Com_AdjustMaxFPS, inlined there). 0: uncapped.
static int R_MaxFps()
{
	int maxFps = mjpeg_is_encoding() ? CL_Demo_GetMaxFps() : com_maxfps->current.integer;
	if (com_timescaleValue < 0.1)
	{
		int slowed = (int)(com_timescaleValue * 320.0);
		if (slowed < 1)
			slowed = 1;
		if (maxFps == 0 || slowed < maxFps)
			maxFps = slowed;
	}
	return maxFps;
}

// Sleeps about `ticks`: on the timer for all but the last half millisecond, which the caller spins through. Without
// the timer (before Windows 10 1803), Sleep(1) while more than a millisecond and a half is left.
static void R_SleepTicks(long long ticks)
{
	long long spin = s_qpcFrequency / 2000;
	if (ticks <= spin)
	{
		__builtin_ia32_pause();
		return;
	}
	long long sleep100ns = (ticks - spin) * 10000000 / s_qpcFrequency;
	if (s_frameTimer)
	{
		LARGE_INTEGER due;
		due.QuadPart = -sleep100ns;  // relative
		if (SetWaitableTimer(s_frameTimer, &due, 0, 0, 0, FALSE))
		{
			WaitForSingleObject(s_frameTimer, INFINITE);
			return;
		}
	}
	if (sleep100ns >= 10000)
		Sleep(1);
	else
		__builtin_ia32_pause();
}

static long long s_deadline;  // this frame's start on the counter, for R_FinishCoarseWait

static bool R_MillisecondWaitDone()
{
	return (int)(sub_14033CFE0() - g_waitRendererTime) >= 0;
}

// R_ProcessWorkerCmdsWithTimeout's test while the frame waits: done once both the millisecond wait and the cadence
// are within 2 ms (its own waits last up to about a millisecond each), or over.
static int R_FinishCoarseWait()
{
	long long twoMs = s_qpcFrequency / 500;
	if ((int)(sub_14033CFE0() - g_waitRendererTime) < -2)
		return 0;
	return s_deadline - R_Qpc() <= twoMs;
}

// Store 1401E0220
void R_SyncGpu(WorkCallback workCallback)
{
	if (!R_CheckLostDevice())
		return;
	if (!s_qpcFrequency)
	{
		LARGE_INTEGER frequency;
		QueryPerformanceFrequency(&frequency);
		s_qpcFrequency = frequency.QuadPart;
		s_frameTimer = CreateWaitableTimerExW(0, 0, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
	}
	int beginTime = (int)sub_14033CFE0();
	if (g_sceneUpdateSound)
	{
		sub_1401E04D0();
		if (!Sys_IsRendererReady2() || g_frontEndSwapFrame - g_gpuSwapFrame > 1)
		{
			g_sceneUpdateSound = 0;
			CL_UpdateSound();
		}
	}
	if (workCallback)
	{
		do
		{
			sub_1401E04D0();
			if (Sys_IsRendererReady2() && g_frontEndSwapFrame - g_gpuSwapFrame <= 1)
				break;
		} while (workCallback(R_TscDeadline()));
	}
	R_ProcessWorkerCmdsWithTimeout(R_FinishGpuSync, 1);
	int now = (int)sub_14033CFE0();
	int wait = g_maxFpsWaitTime - now + beginTime;
	g_maxFpsWaitTime = 0;
	if (wait < 0)
		wait = 0;
	sub_1401E04D0();
	if (g_frontEndSwapFrame != g_gpuSwapFrame)
	{
		int smpBegin = g_beginSmpFrameTimeValid ? g_beginSmpFrameTime : g_prevBeginSmpFrameTime;
		int sinceSmpBegin = beginTime - smpBegin;
		if (sinceSmpBegin > 12)
			sinceSmpBegin = 12;
		int pacing = sinceSmpBegin - (now - g_renderCompleteTime);
		if (wait < pacing)
			wait = pacing;
	}
	if (g_sceneUpdateSound && wait > 0)
	{
		g_sceneUpdateSound = 0;
		CL_UpdateSound();
	}
	g_waitRendererTime = wait + now;
	if (workCallback)
	{
		while ((int)(sub_14033CFE0() - g_waitRendererTime) < 0)
		{
			if (!workCallback(R_TscDeadline()))
				break;
		}
	}

	// The cadence: this frame starts at s_frameStart, or now when there is none yet.
	int maxFps = R_MaxFps();
	long long period = maxFps > 0 ? s_qpcFrequency / maxFps : 0;
	s_deadline = period ? s_frameStart : 0;
	R_ProcessWorkerCmdsWithTimeout(R_FinishCoarseWait, 1);
	for (;;)
	{
		long long qpc = R_Qpc();
		bool cadenceDone = qpc >= s_deadline;
		if (cadenceDone && R_MillisecondWaitDone())
		{
			// the next frame one period after this one was due, unless this one is more than a period late
			s_frameStart = period ? (qpc - s_deadline < period ? s_deadline + period : qpc + period) : 0;
			return;
		}
		// only the millisecond clock left: a quarter of a millisecond at a time
		R_SleepTicks(cadenceDone ? s_qpcFrequency * 3 / 4000 : s_deadline - qpc);
	}
}
