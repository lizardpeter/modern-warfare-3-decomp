// gfx_d3d/r_init.cpp: the main thread's wait for the GPU and the frame cap (Store VAs, records/names.tsv; the Xbox 360
// reference is R_SyncGpu, r_init.cpp:3498).
#include <windows.h>

#include "gfx_d3d/r_init.h"

// One millisecond in time-stamp counter ticks from now: the deadline R_SyncGpu hands a work callback.
static inline unsigned long long R_TscDeadline()
{
	return __builtin_ia32_rdtsc() + (unsigned long long)(1.0 / msecPerRawTimerTick);
}

// Store 1401E0220
// Waits until the GPU is at most one frame behind, then until the frame cap and the render thread's pacing allow the
// next frame, running render worker commands (or the callback) meanwhile. The PC build sleeps a millisecond first
// (B0009) and, where the reference's wait ends on the millisecond clock, so does this one (B0010).
void R_SyncGpu(WorkCallback workCallback)
{
	Sleep(1);
	if (!R_CheckLostDevice())
		return;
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
	R_ProcessWorkerCmdsWithTimeout(R_FinishWaitRenderer, 1);
}
