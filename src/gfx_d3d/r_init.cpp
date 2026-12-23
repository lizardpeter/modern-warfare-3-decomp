// gfx_d3d/r_init.cpp: the main thread's wait for the GPU and the frame cap (Store VAs, records/names.tsv; the Xbox 360
// reference is R_SyncGpu, r_init.cpp:3498).
#include <windows.h>

#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_image.h"
#include "gfx_d3d/r_model_lighting.h"
#include "gfx_d3d/r_state.h"

#include <stdio.h>
#include <stdlib.h>

#include "qcommon/dvar.h"

const char *va(const char *format, ...);
void R_CreateDynamicBuffers();
void R_CreateParticleCloudBuffer();
void sub_140202C50();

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
	R_ProcessWorkerCmdsWithTimeout(R_FinishWaitRenderer, 1);
}

// ---- display modes

// IDirect3D9's methods R_EnumDisplayModes calls, by vtable slot
typedef unsigned int(__stdcall *GetAdapterModeCountFn)(IDirect3D9 *, unsigned int adapter, unsigned int format);
typedef long(__stdcall *EnumAdapterModesFn)(IDirect3D9 *, unsigned int adapter, unsigned int format,
                                            unsigned int mode, D3DDISPLAYMODE *out);
typedef HMONITOR(__stdcall *GetAdapterMonitorFn)(IDirect3D9 *, unsigned int adapter);

static void *const *D3D9_Vtable(IDirect3D9 *d3d9)
{
	return *(void *const *const *)d3d9;
}

// Store 1401DE5D0 (a leaf: R_EnumDisplayModes' qsort order)
int R_CompareDisplayModes(const void *a, const void *b)
{
	const D3DDISPLAYMODE *modeA = (const D3DDISPLAYMODE *)a;
	const D3DDISPLAYMODE *modeB = (const D3DDISPLAYMODE *)b;
	int delta = (int)(modeA->Width - modeB->Width);
	if (delta)
		return delta;
	delta = (int)(modeA->Height - modeB->Height);
	if (delta)
		return delta;
	return (int)(modeA->RefreshRate - modeB->RefreshRate);
}

// Store 1401DE5F0
int R_CompareRefreshRates(const void *a, const void *b)
{
	return *(const int *)a - *(const int *)b;
}

// Store 1401DE9B0. The monitor's own size (for r_mode's default), then the adapter's X8R8G8B8 modes into
// dx.displayModes: at most the first 256 the adapter reports (B0025), a missing refresh rate taken as 60, sorted by
// size and rate. r_mode's names are the distinct sizes of at least 640x480 ("1920x1080"), its default the monitor's
// size (else the first); r_displayRefresh's the distinct rates of every mode ("144 Hz"), its default the first of at
// least 60. The names go into dx.modeText with sprintf, unbounded, and 256 distinct rates write a slot past the
// 255-entry list on the stack (B0024): both only on what the driver reports.
void R_EnumDisplayModes(unsigned int adapterIndex)
{
	MONITORINFO info;
	int refreshRates[256];       // from [1]: the distinct rates, sorted as they come
	int resolutions[2 + 2 * 256];  // from [2]: the distinct sizes, width then height

	HMONITOR monitor = ((GetAdapterMonitorFn)D3D9_Vtable(dx.d3d9)[15])(dx.d3d9, dx.adapterIndex);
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

	unsigned int modeCount = ((GetAdapterModeCountFn)D3D9_Vtable(dx.d3d9)[6])(dx.d3d9, adapterIndex, 0x16);
	dx.displayModeCount = 0;
	for (unsigned int modeIndex = 0; modeIndex < modeCount; ++modeIndex)
	{
		if (dx.displayModeCount >= 256)
			break;
		long hr = ((EnumAdapterModesFn)D3D9_Vtable(dx.d3d9)[7])(dx.d3d9, adapterIndex, 0x16, modeIndex,
		                                                        &dx.displayModes[dx.displayModeCount]);
		if (hr >= 0)
		{
			if (!dx.displayModes[dx.displayModeCount].RefreshRate)
				dx.displayModes[dx.displayModeCount].RefreshRate = 60;
			++dx.displayModeCount;
		}
	}
	qsort(dx.displayModes, dx.displayModeCount, sizeof(D3DDISPLAYMODE), R_CompareDisplayModes);

	int resolutionCount = 0;
	int refreshRateCount = 0;
	for (unsigned int i = 0; i < dx.displayModeCount; ++i)
	{
		const D3DDISPLAYMODE *mode = &dx.displayModes[i];
		int width = (int)mode->Width;
		int height = (int)mode->Height;
		if ((resolutionCount < 1 || resolutions[2 * resolutionCount] != width
		     || resolutions[2 * resolutionCount + 1] != height)
		    && width >= 640 && height >= 480)
		{
			++resolutionCount;
			resolutions[2 * resolutionCount] = width;
			resolutions[2 * resolutionCount + 1] = height;
		}
		int rate = (int)mode->RefreshRate;
		int at = refreshRateCount;
		bool known = false;
		for (int r = 0; r < refreshRateCount; ++r)
			if (refreshRates[r + 1] == rate)
			{
				known = true;
				break;
			}
		if (known)
			continue;
		while (at > 0 && refreshRates[at] > rate)
		{
			refreshRates[at + 1] = refreshRates[at];
			--at;
		}
		refreshRates[at + 1] = rate;  // B0024: index 256 for a 256th distinct rate
		++refreshRateCount;
	}

	char *text = dx.modeText;
	if (!resolutionCount)
	{
		Sys_DirectXFatalError((unsigned long long)va("No valid resolutions of %i x %i or above found", 640, 480));
	}
	int defaultMode = 0;
	int i;
	for (i = 0; i < resolutionCount; ++i)
	{
		int width = resolutions[2 * i + 2];
		int height = resolutions[2 * i + 3];
		dx.resolutionNameTable[i] = text;
		text += sprintf(text, "%ix%i", width, height) + 1;
		if (resolutions[2 * defaultMode + 2] < 640 || resolutions[2 * defaultMode + 3] < 480)
			defaultMode = i;
		if (dx.adapterNativeIsValid && width == dx.adapterNativeWidth && height == dx.adapterNativeHeight)
			defaultMode = i;
	}
	dx.resolutionNameTable[i] = nullptr;
	r_mode = Dvar_RegisterEnum("r_mode", dx.resolutionNameTable, defaultMode, 0x103, "Direct X resolution mode");

	qsort(&refreshRates[1], refreshRateCount, sizeof(int), R_CompareRefreshRates);
	int defaultRate = 0;
	for (i = 0; i < refreshRateCount; ++i)
	{
		dx.refreshRateNameTable[i] = text;
		text += sprintf(text, "%i Hz", refreshRates[i + 1]) + 1;
		if (refreshRates[defaultRate + 1] < 60)
			defaultRate = i;
	}
	dx.refreshRateNameTable[i] = nullptr;
	r_displayRefresh = Dvar_RegisterEnum("r_displayRefresh", dx.refreshRateNameTable, defaultRate, 0x4103,
	                                     "Refresh rate");
}

// Store 1401DF8A0  gfx_d3d/r_init.cpp:3454
// The back end's frame pacing (R_SyncGpu reads it): the swap begins.
void R_RenderBegin()
{
	g_prevBeginSmpFrameTime = g_beginSmpFrameTime;
	g_beginSmpFrameTimeValid = 0;
	g_beginSmpFrameTime = Sys_Milliseconds();
}

// Store 1401DF8D0  gfx_d3d/r_init.cpp:3465
void R_RenderCompleted()
{
	g_renderCompleteTime = Sys_Milliseconds();
	g_beginSmpFrameTimeValid = 1;
}

// Store 1401B9600  gfx_d3d (PC only)
// The ambient occlusion's 4 x 4 texture of random rotations, when the device can do it, and the dvar that says so.
void sub_1401B9600()
{
	bool supported = data_14442F439;
	if (supported)
	{
		data_1441909F0 = Image_AllocProg(12, 4, 1);  // $random_rotations
		Image_Setup(data_1441909F0, 4, 4, 1, 2, 0x70, "<random rotations>");  // D3DFMT_G16R16F
		sub_1401B9370(data_1441909F0);
	}
	Dvar_RegisterBool("r_supportsSSAO", supported, 0x2000, "True if the videocard supports features needed for SSAO");
}

// Store 1401DE770  gfx_d3d/r_init.cpp:1259 (the PC version)
// Makes everything a new or reset device needs: render targets, the frame's buffers, the particle clouds, and the
// queries (events for the GPU's progress, occlusion for the sun and the pixel count). False when an event query can't
// be made.
bool R_CreateForInitOrReset()
{
	R_InitRenderTargets();
	RB_InitOcclusionQueries();
	if (!g_allocateMinimalResources)
	{
		R_InitRenderBuffers();
		R_InitModelLightingImage();
		sub_140202C50();
	}
	R_CreateDynamicBuffers();
	sub_1401B9600();
	if (!g_allocateMinimalResources)
		R_CreateParticleCloudBuffer();
	data_144435BF8 = 0;
	data_144435C50 = false;
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	if (device->lpVtbl->CreateQuery(device, 8, &data_144435C48) < 0)  // D3DQUERYTYPE_EVENT
		return false;
	for (unsigned int i = 0; i < 32; ++i)
	{
		device = (IDirect3DDevice9 *)dx.device;
		if (device->lpVtbl->CreateQuery(device, 8, &data_144435AF8[i]) < 0)
			return false;
	}
	if (!g_allocateMinimalResources)
	{
		sub_1401B7110();
		RB_AllocSunSpriteQueries();
		IDirect3DQuery9 *query;
		device = (IDirect3DDevice9 *)dx.device;
		if (device->lpVtbl->CreateQuery(device, 9, &query) < 0)  // D3DQUERYTYPE_OCCLUSION
			query = nullptr;
		data_14442F440 = query;
	}
	return true;
}
