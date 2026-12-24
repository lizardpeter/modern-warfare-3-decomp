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
//
// With Vulkan the frame does its waiting at its start instead (P0042, enhanced/gfx_vk/engine/r_latency.cpp), before it reads
// any input, with the same cap: R_SyncGpu, which the engine calls after the keys are read, then has nothing to wait for.
#include <windows.h>

#include <stdlib.h>

#include "enhanced/frame_latency.h"
#include "gfx_d3d/r_init.h"
#include "qcommon/common.h"
#include "qcommon/dvar.h"

const char *va(const char *format, ...);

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
int R_MaxFps()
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
// R_StartFrameTimer first.
void R_SleepTicks(long long ticks)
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

static void R_StartFrameTimer()
{
	if (s_qpcFrequency)
		return;
	LARGE_INTEGER frequency;
	QueryPerformanceFrequency(&frequency);
	s_qpcFrequency = frequency.QuadPart;
	s_frameTimer = CreateWaitableTimerExW(0, 0, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
}

static long long s_deadline;  // this frame's start on the counter, for R_FinishCoarseWait

static bool R_MillisecondWaitDone()
{
	return (int)(Sys_Milliseconds() - g_waitRendererTime) >= 0;
}

// R_ProcessWorkerCmdsWithTimeout's test while the frame waits: done once both the millisecond wait and the cadence
// are within 2 ms (its own waits last up to about a millisecond each), or over.
static int R_FinishCoarseWait()
{
	long long twoMs = s_qpcFrequency / 500;
	if ((int)(Sys_Milliseconds() - g_waitRendererTime) < -2)
		return 0;
	return s_deadline - R_Qpc() <= twoMs;
}

// The cadence: this frame starts at s_frameStart, or now when there is none yet; and not before g_waitRendererTime.
void R_WaitForFrameCap()
{
	R_StartFrameTimer();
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

bool r_frameSynced;

// Store 1401E0220
void R_SyncGpu(WorkCallback workCallback)
{
	if (r_frameSynced)
	{
		// the frame waited at its start (P0042); the sound the original updates while it waits here is due all the same
		r_frameSynced = false;
		g_maxFpsWaitTime = 0;
		if (!R_CheckLostDevice())  // the window's side of full screen and HDR has its turn here in every frame
			return;
		if (g_sceneUpdateSound)
		{
			g_sceneUpdateSound = 0;
			CL_UpdateSound();
		}
		return;
	}
	if (!R_CheckLostDevice())
		return;
	R_StartFrameTimer();
	int beginTime = (int)Sys_Milliseconds();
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
	int now = (int)Sys_Milliseconds();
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
		while ((int)(Sys_Milliseconds() - g_waitRendererTime) < 0)
		{
			if (!workCallback(R_TscDeadline()))
				break;
		}
	}
	R_WaitForFrameCap();
}

// ---- display modes (P0031; B0024, B0025)
//
// The original R_EnumDisplayModes (src/gfx_d3d/r_init.cpp) keeps the first 256 modes the adapter reports, duplicates
// and sizes below 640x480 included (B0025): a high-refresh monitor reports more (every size at every rate, often
// twice), and the ones past 256 are the largest sizes and the highest rates, so the monitor's own 4K 240 Hz may not
// be offered at all. Its names are written into dx.modeText unbounded and its refresh-rate list has one slot too few
// for 256 rates (B0024). Here:
// - up to 4096 modes are read; sizes below 640x480 (r_mode never offers them) and exact duplicates are skipped;
// - when more than 256 remain, every mode of the monitor's own size is kept, then the highest rates first (ties: the
//   larger size), and the table is sorted as before;
// - names stop (the list ends there) rather than run past dx.modeText; the rates' list holds all 256;
// - the rates offered are those of the kept modes (the original also lists rates only sizes below 640x480 have).
// The rest, the defaults included, is the original's. R_SetD3DPresentParameters reads the same table.
//
// With the Vulkan renderer there is no IDirect3D9 (dx.d3d9 stays null), and the modes come from Windows, where Direct3D gets
// them: those of the monitor the window opens on (vid_xpos, vid_ypos: the original's choice of adapter, Store 1401DF000).
// r_displayRefresh then defaults to the highest rate the monitor has at its own size.

typedef unsigned int(__stdcall *GetAdapterModeCountFn)(IDirect3D9 *, unsigned int adapter, unsigned int format);
typedef long(__stdcall *EnumAdapterModesFn)(IDirect3D9 *, unsigned int adapter, unsigned int format,
                                            unsigned int mode, D3DDISPLAYMODE *out);
typedef HMONITOR(__stdcall *GetAdapterMonitorFn)(IDirect3D9 *, unsigned int adapter);

#define R_MODES_READ 4096

// Windows' display modes. The declarations are Windows' own (wingdi.h, winuser.h), which the reconstruction doesn't have.
struct R_MONITORINFOEXA
{
	MONITORINFO info;
	char device[32];
};
struct R_DEVMODEA
{
	char unknown0[36];
	unsigned short dmSize;
	char unknown26[0x68 - 38];
	unsigned int dmBitsPerPel;
	unsigned int dmPelsWidth;
	unsigned int dmPelsHeight;
	unsigned int dmDisplayFlags;
	unsigned int dmDisplayFrequency;
	char unknown7C[156 - 0x7C];
};
static_assert(sizeof(R_DEVMODEA) == 156 && __builtin_offsetof(R_DEVMODEA, dmPelsWidth) == 108, "DEVMODEA");
extern "C" __declspec(dllimport) HMONITOR __stdcall MonitorFromPoint(POINT point, DWORD flags);
extern "C" __declspec(dllimport) BOOL __stdcall EnumDisplaySettingsA(const char *device, DWORD mode, R_DEVMODEA *out);

static HMONITOR R_WindowsMonitor()
{
	const dvar_t *x = Dvar_FindMalleableVar("vid_xpos"), *y = Dvar_FindMalleableVar("vid_ypos");
	const POINT point = {x ? x->current.integer : 0, y ? y->current.integer : 0};
	return MonitorFromPoint(point, 1);  // MONITOR_DEFAULTTOPRIMARY
}

// The monitor's modes with 32 bits a pixel (what X8R8G8B8 is), into s_modesRead as Direct3D gives them; how many.
static int R_WindowsModes(HMONITOR monitor, D3DDISPLAYMODE *modes, int max)
{
	R_MONITORINFOEXA info;
	info.info.cbSize = sizeof(info);
	const char *device = GetMonitorInfoA(monitor, &info.info) ? info.device : nullptr;  // null: the primary display
	R_DEVMODEA mode;
	__builtin_memset(&mode, 0, sizeof(mode));
	mode.dmSize = sizeof(mode);
	int count = 0;
	for (DWORD i = 0; count < max && EnumDisplaySettingsA(device, i, &mode); ++i)
	{
		if (mode.dmBitsPerPel != 32)
			continue;
		// 0 and 1 stand for the hardware's default rate, which Direct3D reports as 0
		const unsigned int rate = mode.dmDisplayFrequency > 1 ? mode.dmDisplayFrequency : 0;
		modes[count++] = {mode.dmPelsWidth, mode.dmPelsHeight, rate, 0x16};
	}
	return count;
}

static D3DDISPLAYMODE s_modesRead[R_MODES_READ];

static void *const *R_D3D9Vtable(IDirect3D9 *d3d9)
{
	return *(void *const *const *)d3d9;
}

static int R_ModeOrder(const void *a, const void *b)
{
	const D3DDISPLAYMODE *modeA = (const D3DDISPLAYMODE *)a;
	const D3DDISPLAYMODE *modeB = (const D3DDISPLAYMODE *)b;
	if (modeA->Width != modeB->Width)
		return modeA->Width < modeB->Width ? -1 : 1;
	if (modeA->Height != modeB->Height)
		return modeA->Height < modeB->Height ? -1 : 1;
	if (modeA->RefreshRate != modeB->RefreshRate)
		return modeA->RefreshRate < modeB->RefreshRate ? -1 : 1;
	return 0;
}

// The modes to keep first: the monitor's own size, then the higher rate, then the larger size.
static int R_ModeKeepOrder(const void *a, const void *b)
{
	const D3DDISPLAYMODE *modeA = (const D3DDISPLAYMODE *)a;
	const D3DDISPLAYMODE *modeB = (const D3DDISPLAYMODE *)b;
	bool nativeA = dx.adapterNativeIsValid && (int)modeA->Width == dx.adapterNativeWidth
	               && (int)modeA->Height == dx.adapterNativeHeight;
	bool nativeB = dx.adapterNativeIsValid && (int)modeB->Width == dx.adapterNativeWidth
	               && (int)modeB->Height == dx.adapterNativeHeight;
	if (nativeA != nativeB)
		return nativeA ? -1 : 1;
	if (modeA->RefreshRate != modeB->RefreshRate)
		return modeA->RefreshRate > modeB->RefreshRate ? -1 : 1;
	unsigned long long areaA = (unsigned long long)modeA->Width * modeA->Height;
	unsigned long long areaB = (unsigned long long)modeB->Width * modeB->Height;
	if (areaA != areaB)
		return areaA > areaB ? -1 : 1;
	return R_ModeOrder(a, b);
}

static int R_RateOrder(const void *a, const void *b)
{
	int rateA = *(const int *)a, rateB = *(const int *)b;
	return rateA < rateB ? -1 : rateA > rateB ? 1 : 0;
}

// A heapsort: the order is the enhanced build's own, whatever qsort's comparator conventions.
template <typename T>
static void R_Sort(T *items, int count, int (*order)(const void *, const void *))
{
	auto sift = [&](int root, int end) {
		for (;;)
		{
			int child = 2 * root + 1;
			if (child >= end)
				return;
			if (child + 1 < end && order(&items[child], &items[child + 1]) < 0)
				++child;
			if (order(&items[root], &items[child]) >= 0)
				return;
			T swap = items[root];
			items[root] = items[child];
			items[child] = swap;
			root = child;
		}
	};
	for (int i = count / 2 - 1; i >= 0; --i)
		sift(i, count);
	for (int end = count - 1; end > 0; --end)
	{
		T swap = items[0];
		items[0] = items[end];
		items[end] = swap;
		sift(0, end);
	}
}

// Appends "<a>x<b>" (b >= 0) or "<a> Hz" (b < 0) to dx.modeText at *used: the name, or nullptr when it doesn't fit.
static const char *R_ModeName(int *used, int a, int b)
{
	char text[32];
	int n = 0;
	int values[2] = {a, b};
	for (int v = 0; v < (b >= 0 ? 2 : 1); ++v)
	{
		if (v)
			text[n++] = 'x';
		unsigned int u = values[v] < 0 ? 0u - (unsigned int)values[v] : (unsigned int)values[v];
		char digits[12];
		int d = 0;
		do
			digits[d++] = (char)('0' + u % 10);
		while (u /= 10);
		if (values[v] < 0)
			text[n++] = '-';
		while (d)
			text[n++] = digits[--d];
	}
	if (b < 0)
	{
		const char *hz = " Hz";
		for (; *hz; ++hz)
			text[n++] = *hz;
	}
	text[n++] = 0;
	if (*used + n > (int)sizeof(dx.modeText))
		return nullptr;
	char *name = &dx.modeText[*used];
	for (int i = 0; i < n; ++i)
		name[i] = text[i];
	*used += n;
	return name;
}

// Store 1401DE9B0
void R_EnumDisplayModes(unsigned int adapterIndex)
{
	MONITORINFO info;
	HMONITOR monitor = dx.d3d9 ? ((GetAdapterMonitorFn)R_D3D9Vtable(dx.d3d9)[15])(dx.d3d9, dx.adapterIndex)
	                           : R_WindowsMonitor();
	info.cbSize = sizeof(info);
	if (GetMonitorInfoA(monitor, &info))
	{
		dx.adapterNativeWidth = info.rcMonitor.right - info.rcMonitor.left;
		dx.adapterNativeHeight = info.rcMonitor.bottom - info.rcMonitor.top;
		dx.adapterNativeIsValid = true;
	}
	else
	{
		dx.adapterNativeWidth = GetSystemMetrics(SM_CXSCREEN);
		dx.adapterNativeHeight = GetSystemMetrics(SM_CYSCREEN);
		dx.adapterNativeIsValid = dx.adapterNativeWidth > 0 && dx.adapterNativeHeight > 0;
	}

	// every usable mode, once
	unsigned int reported = dx.d3d9 ? ((GetAdapterModeCountFn)R_D3D9Vtable(dx.d3d9)[6])(dx.d3d9, adapterIndex, 0x16)
	                                : R_WindowsModes(monitor, s_modesRead, R_MODES_READ);
	int count = 0;
	for (unsigned int modeIndex = 0; modeIndex < reported && count < R_MODES_READ; ++modeIndex)
	{
		D3DDISPLAYMODE mode;
		if (!dx.d3d9)
			mode = s_modesRead[modeIndex];  // the ones kept go in their places from the front: never past this one
		else if (((EnumAdapterModesFn)R_D3D9Vtable(dx.d3d9)[7])(dx.d3d9, adapterIndex, 0x16, modeIndex, &mode) < 0)
			continue;
		if (!mode.RefreshRate)
			mode.RefreshRate = 60;
		if ((int)mode.Width < 640 || (int)mode.Height < 480)
			continue;
		s_modesRead[count++] = mode;
	}
	R_Sort(s_modesRead, count, R_ModeOrder);
	int distinct = 0;
	for (int i = 0; i < count; ++i)
		if (!distinct || R_ModeOrder(&s_modesRead[i], &s_modesRead[distinct - 1]))
			s_modesRead[distinct++] = s_modesRead[i];
	if (distinct > 256)
		R_Sort(s_modesRead, distinct, R_ModeKeepOrder);
	dx.displayModeCount = distinct > 256 ? 256 : distinct;
	for (unsigned int i = 0; i < dx.displayModeCount; ++i)
		dx.displayModes[i] = s_modesRead[i];
	R_Sort(dx.displayModes, (int)dx.displayModeCount, R_ModeOrder);

	// the sizes, and the rates
	int resolutionCount = 0;
	int refreshRates[256];
	int refreshRateCount = 0;
	for (unsigned int i = 0; i < dx.displayModeCount; ++i)
	{
		const D3DDISPLAYMODE *mode = &dx.displayModes[i];
		if (!i || mode->Width != dx.displayModes[i - 1].Width || mode->Height != dx.displayModes[i - 1].Height)
			++resolutionCount;
		bool known = false;
		for (int r = 0; r < refreshRateCount; ++r)
			known = known || refreshRates[r] == (int)mode->RefreshRate;
		if (!known)
			refreshRates[refreshRateCount++] = (int)mode->RefreshRate;
	}
	if (!resolutionCount)
	{
		Sys_DirectXFatalError((unsigned long long)va("No valid resolutions of %i x %i or above found", 640, 480));
	}

	int used = 0;
	int defaultMode = 0;
	int names = 0;
	for (unsigned int i = 0; i < dx.displayModeCount; ++i)
	{
		const D3DDISPLAYMODE *mode = &dx.displayModes[i];
		if (i && mode->Width == dx.displayModes[i - 1].Width && mode->Height == dx.displayModes[i - 1].Height)
			continue;
		const char *name = R_ModeName(&used, (int)mode->Width, (int)mode->Height);
		if (!name)
			break;
		if (dx.adapterNativeIsValid && (int)mode->Width == dx.adapterNativeWidth
		    && (int)mode->Height == dx.adapterNativeHeight)
			defaultMode = names;
		dx.resolutionNameTable[names++] = name;
	}
	dx.resolutionNameTable[names] = nullptr;
	r_mode = Dvar_RegisterEnum("r_mode", dx.resolutionNameTable, defaultMode, 0x103, "Direct X resolution mode");

	R_Sort(refreshRates, refreshRateCount, R_RateOrder);
	int defaultRate = 0;
	names = 0;
	for (int i = 0; i < refreshRateCount; ++i)
	{
		const char *name = R_ModeName(&used, refreshRates[i], -1);
		if (!name)
			break;
		if (refreshRates[defaultRate] < 60)
			defaultRate = names;
		dx.refreshRateNameTable[names++] = name;
	}
	dx.refreshRateNameTable[names] = nullptr;
	// With Vulkan full screen works (the Store's Direct3D build turns it off, B0056), and the highest rate the monitor
	// has at its own size is what a player who never chose one wants, not the lowest from 60 up.
	for (unsigned int i = 0; !dx.d3d9 && i < dx.displayModeCount; ++i)
	{
		const D3DDISPLAYMODE *mode = &dx.displayModes[i];
		if (!dx.adapterNativeIsValid || (int)mode->Width != dx.adapterNativeWidth || (int)mode->Height != dx.adapterNativeHeight)
			continue;
		for (int rate = defaultRate; rate < names; ++rate)
			if (refreshRates[rate] == (int)mode->RefreshRate)
				defaultRate = rate;
	}
	r_displayRefresh = Dvar_RegisterEnum("r_displayRefresh", dx.refreshRateNameTable, defaultRate, 0x4103,
	                                     "Refresh rate");
}
