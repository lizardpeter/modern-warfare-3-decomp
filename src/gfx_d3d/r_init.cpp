// gfx_d3d/r_init.cpp: the main thread's wait for the GPU and the frame cap (Store VAs, records/names.tsv; the Xbox 360
// reference is R_SyncGpu, r_init.cpp:3498).
#include <windows.h>

#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_buffers.h"
#include "gfx_d3d/r_draw_bsp.h"
#include "gfx_d3d/r_draw_staticmodel.h"
#include "gfx_d3d/r_material.h"
#include "gfx_d3d/r_rendertarget.h"
#include "gfx_d3d/rb_backend.h"
#include "gfx_d3d/rb_shadow.h"
#include "gfx_d3d/rb_tess.h"
#include "gfx_d3d/r_image.h"
#include "gfx_d3d/r_model_lighting.h"
#include "gfx_d3d/r_state.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "qcommon/dvar.h"
#include "universal/q_shared.h"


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

// ---- the device's life

static inline IDirect3DDevice9 *R_Device()
{
	return (IDirect3DDevice9 *)dx.device;
}

// Whether the device can be used at all (R_DeviceLost's test): not D3DERR_DEVICELOST or D3DERR_DEVICENOTRESET.
static inline bool R_DeviceIsUsable(long hr)
{
	return hr != (long)0x88760868 && hr != (long)0x88760869;
}

// Store 1401DDE10  comutil.h
// _com_error's destructor, freeing the object itself with flags & 1.
ComError *sub_1401DDE10(ComError *error, unsigned int flags)
{
	error->vftable = data_140497588;
	if (error->errorInfo)
		(*error->errorInfo)->Release(error->errorInfo);
	if (error->message)
		LocalFree(error->message);
	if (flags & 1)
		sub_14043AD38(error, sizeof(ComError));
	return error;
}

// _com_error::ErrorMessage: the system's text for the error without its line end, or its number as text; kept in the
// object. Null when there is no memory for it.
static inline const char *ComError_ErrorMessage(ComError *error)
{
	const unsigned int flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
	FormatMessageA(flags, nullptr, error->hresult, 0x400, (char *)&error->message, 0, nullptr);
	if (error->message)
	{
		size_t length = strlen(error->message);
		if (length > 1 && error->message[length - 1] == '\n')
		{
			error->message[length - 1] = 0;
			if (error->message[length - 2] == '\r')
				error->message[length - 2] = 0;
		}
	}
	else
	{
		error->message = (char *)LocalAlloc(0, 32);
		if (error->message)
		{
			unsigned long hr = error->hresult;
			unsigned short code = hr >= 0x80040200 && hr <= 0x8004FFFF ? (unsigned short)(hr - 0x80040200) : 0;
			if (code)
				sprintf_s(error->message, 32, "IDispatch error #%d", code);
			else
				sprintf_s(error->message, 32, "Unknown error 0x%0lX", hr);
		}
	}
	return error->message;
}

// Store 1401DEDC0  gfx_d3d/r_init.cpp:315 (the PC version)
// An HRESULT as text, in a buffer the next call writes over.
const char *R_ErrorDescription(long hr)
{
	ComError error;
	error.vftable = data_140497588;
	error.hresult = hr;
	error.errorInfo = nullptr;
	error.message = nullptr;
	const char *message = ComError_ErrorMessage(&error);
	if (message)
	{
		I_strncpyz(data_144435CF0, message, sizeof(data_144435CF0));
	}
	else
	{
		char *buffer;
		FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
			hr, 0x400, (char *)&buffer, 0, nullptr);
		if (buffer)
		{
			I_strncpyz(data_144435CF0, buffer, sizeof(data_144435CF0));
			LocalFree(buffer);
		}
		else
		{
			Com_sprintf(data_144435CF0, sizeof(data_144435CF0), "(error 0x%x)", hr);
		}
	}
	sub_1401DDE10(&error, 0);
	return data_144435CF0;
}

// Store 1401DE670  gfx_d3d/r_init.cpp:1554 (the PC version)
// Makes the device: 20 tries, 100 ms apart, then the same on the first adapter if it was another. Notes the desktop's
// size (the back buffer's when it can't be read) for the pixels' shape.
long R_CreateDeviceInternal(HWND hwnd, unsigned int behavior, D3DPRESENT_PARAMETERS *d3dpp)
{
	for (;;)
	{
		long hr;
		for (int attempt = 0; attempt != 20; ++attempt)
		{
			hr = dx.d3d9->lpVtbl->CreateDevice(dx.d3d9, dx.adapterIndex, 1, hwnd, behavior, d3dpp, &dx.device);  // D3DDEVTYPE_HAL
			if (hr >= 0)
			{
				D3DDISPLAYMODE mode;
				if (dx.d3d9->lpVtbl->GetAdapterDisplayMode(dx.d3d9, dx.adapterIndex, &mode) >= 0)
				{
					dx.adapterFullscreenWidth = mode.Width;
					dx.adapterFullscreenHeight = mode.Height;
				}
				else
				{
					dx.adapterFullscreenWidth = d3dpp->BackBufferWidth;
					dx.adapterFullscreenHeight = d3dpp->BackBufferHeight;
				}
				return hr;
			}
			Sleep(100);
		}
		if (!dx.adapterIndex)
			return hr;
		dx.adapterIndex = 0;
	}
}

// Store 1401DF920  gfx_d3d/r_init.cpp:439 (the PC version, R_SetupAntiAliasing inlined)
// How the device shows its frames: one back buffer, discarded, at the display's size, the sample count the device has
// at or below r_aaSamples (asked of adapter 0, whichever is used) with its quality up to r_aaMaxQuality, and r_vsync.
void R_SetD3DPresentParameters(D3DPRESENT_PARAMETERS *d3dpp, const GfxWindowParms *wndParms)
{
	int samples = wndParms->aaSamples;
	for (;; --samples)
	{
		if (samples <= 1)
		{
			dx.multiSampleType = 0;
			dx.multiSampleQuality = 0;
			break;
		}
		unsigned int qualityLevels;
		dx.multiSampleType = samples;
		if (dx.d3d9->lpVtbl->CheckDeviceMultiSampleType(dx.d3d9, 0, 1, 0x15, 1, samples, &qualityLevels) >= 0)
		{
			unsigned int quality = qualityLevels - 1;
			if (quality > r_aaMaxQuality->current.unsignedInt)
				quality = r_aaMaxQuality->current.unsignedInt;
			dx.multiSampleQuality = quality;
			break;
		}
	}
	memset(d3dpp, 0, sizeof(*d3dpp));
	d3dpp->BackBufferWidth = wndParms->displayWidth;
	d3dpp->BackBufferHeight = wndParms->displayHeight;
	d3dpp->BackBufferFormat = 0x15;  // D3DFMT_A8R8G8B8
	d3dpp->BackBufferCount = 1;
	d3dpp->MultiSampleType = dx.multiSampleType;
	d3dpp->MultiSampleQuality = dx.multiSampleQuality;
	d3dpp->SwapEffect = 1;  // D3DSWAPEFFECT_DISCARD
	d3dpp->AutoDepthStencilFormat = dx.depthStencilFormat;
	d3dpp->PresentationInterval = r_vsync->current.enabled ? 1 : 0x80000000;  // ONE, IMMEDIATE
	d3dpp->hDeviceWindow = wndParms->hwnd;
	d3dpp->Flags = 0;
	if (wndParms->windowMode)
	{
		d3dpp->Windowed = 1;
		d3dpp->FullScreen_RefreshRateInHz = 0;
	}
	else
	{
		d3dpp->Windowed = 0;
		d3dpp->FullScreen_RefreshRateInHz = wndParms->hz;
	}
}

// R_SetShadowmapFormats_DX (r_init.cpp:750, inlined): shadow maps are depth textures drawn without a colour target when
// the device takes one of these pairs, else R32F colour targets.
static inline void R_SetShadowmapFormats_DX(unsigned int adapterIndex)
{
	unsigned int formats[4][2] = {  // depth texture, colour target
		{0x4B, 0x4C4C554E},         // D24S8, 'NULL'
		{0x4B, 0x17},               // R5G6B5
		{0x4B, 0x16},               // X8R8G8B8
		{0x4B, 0x15},               // A8R8G8B8
	};
	for (unsigned int i = 0; i < 4; ++i)
	{
		unsigned int depthFormat = formats[i][0];
		unsigned int colorFormat = formats[i][1];
		if (dx.d3d9->lpVtbl->CheckDepthStencilMatch(dx.d3d9, adapterIndex, 1, 0x16, colorFormat, depthFormat) == 0
			&& dx.d3d9->lpVtbl->CheckDeviceFormat(dx.d3d9, adapterIndex, 1, 0x16, 2, 3, depthFormat) == 0)  // DEPTHSTENCIL
		{
			data_14442F428 = depthFormat;
			data_14442F42C = colorFormat;
			data_14442F430 = 2;
			data_14442F424 = true;
			data_14442F434 = 0x62;
			return;
		}
	}
	data_14442F428 = 0x72;  // D3DFMT_R32F
	data_14442F42C = 0x4D;  // D3DFMT_D24X8
	data_14442F430 = 3;
	data_14442F424 = false;
	data_14442F434 = 0x61;
}

// Store 1401DFEB0  gfx_d3d/r_init.cpp:808 (the PC version)
// What the adapter can do, into vidConfig and gfxMetrics; which of the renderer's code paths it runs (r_rendererInUse);
// and how shadow maps are made.
void R_StoreDirect3DCaps(unsigned int adapterIndex)
{
	D3DCAPS9 caps;
	long hr;
	int attempt = 0;
	while ((hr = dx.d3d9->lpVtbl->GetDeviceCaps(dx.d3d9, adapterIndex, 1, &caps)) < 0)
	{
		Sleep(100);
		if (++attempt == 20)
		{
			Sys_DirectXFatalError((unsigned long long)va("GetDeviceCaps failed: %s", R_ErrorDescription(hr)));
			break;
		}
	}

	unsigned int availableRenderers = sub_1401C2C00(&caps);
	int renderer = 1;  // GFX_RENDERER_COUNT
	for (int i = 0; i != 1; ++i)
	{
		if (availableRenderers >> i & 1)
			renderer = i;
	}
	if (renderer == 1)
		Com_Error(ERR_FATAL, "No valid rendering code path detected.\n");
	int preference = r_rendererPreference->current.integer;
	if (preference != 1 && (availableRenderers >> (preference & 0x1F) & 1))
		renderer = preference;
	Dvar_SetInt(r_rendererInUse, renderer);

	int pixelSamplers;
	if ((caps.PixelShaderVersion & 0xFF00) == 0x100)
		pixelSamplers = (unsigned char)caps.PixelShaderVersion == 4 ? 6 : 4;
	else
		pixelSamplers = 16;
	data_144432698 = pixelSamplers > 20 ? 20 : pixelSamplers;
	data_14443269C = (caps.VertexShaderVersion & 0xFF00) >= 0x300 ? 4 : 0;
	data_144432694 = (int)caps.MaxTextureHeight < (int)caps.MaxTextureWidth ? caps.MaxTextureHeight : caps.MaxTextureWidth;
	data_1444326A0 = caps.Caps2 >> 17 & 1;                        // D3DCAPS2_FULLSCREENGAMMA
	data_14442F420 = (int)caps.MaxUserClipPlanes < 6 ? caps.MaxUserClipPlanes : 6;
	data_14442F418 = caps.TextureFilterCaps >> 10 & 1;            // D3DPTFILTERCAPS_MINFANISOTROPIC
	data_14442F419 = caps.TextureFilterCaps >> 26 & 1;            // D3DPTFILTERCAPS_MAGFANISOTROPIC
	data_14442F41C = caps.MaxAnisotropy;
	g_slopeScaleDepthBias = caps.RasterCaps >> 25 & 1;            // D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS
	data_14442F436 = caps.TextureCaps >> 16 & 1;                  // D3DPTEXTURECAPS_MIPCUBEMAP
	data_14442F437 = r_aaSamples->current.integer != 1
		&& dx.d3d9->lpVtbl->CheckDeviceFormat(dx.d3d9, adapterIndex, 1, 0x16, 0, 1, 0x41415353) == 0;  // SURFACE, 'SSAA'
	data_14442F438 = dx.d3d9->lpVtbl->CheckDeviceFormat(dx.d3d9, adapterIndex, 1, 0x16, 0x100000, 3, 0x74) == 0;  // QUERY_VERTEXTEXTURE, A32B32G32R32F
	data_14442F439 = dx.d3d9->lpVtbl->CheckDeviceFormat(dx.d3d9, adapterIndex, 1, 0x16, 0, 3, 0x70) == 0;  // G16R16F
	R_SetShadowmapFormats_DX(adapterIndex);
}

// Store 1401DF000  gfx_d3d/r_init.cpp:2736 (the PC version)
// Starts Direct3D. With a device already (the renderer started again in the same window) only its built-in assets are
// registered. Otherwise the adapter is the one whose monitor vid_xpos and vid_ypos lie on, and the window and device
// are tried with the player's settings, then with less until one works: fewer samples, a lower refresh rate, a smaller
// mode, then each display mode; when none does, a message box ends the game.
void R_InitGraphicsApi()
{
	GfxWindowParms wndParms;
	if (dx.device)
	{
		R_InitImages();
		Material_Init();
		sub_1401E2310();
		sub_1401D9440();
		return;
	}
	if (!dx.d3d9)
		dx.d3d9 = Direct3DCreate9(32);  // D3D_SDK_VERSION
	if (dx.d3d9)
	{
		POINT position;
		position.x = Dvar_GetInt("vid_xpos");
		position.y = Dvar_GetInt("vid_ypos");
		HMONITOR monitor = MonitorFromPoint(position, MONITOR_DEFAULTTOPRIMARY);
		unsigned int adapterIndex = 0;
		unsigned int adapterCount = dx.d3d9->lpVtbl->GetAdapterCount(dx.d3d9);
		for (unsigned int i = 0; i < adapterCount; ++i)
		{
			if (monitor && dx.d3d9->lpVtbl->GetAdapterMonitor(dx.d3d9, i) == monitor)
				adapterIndex = i;
		}
		dx.adapterIndex = adapterIndex;
		R_StoreDirect3DCaps(dx.adapterIndex);
		R_EnumDisplayModes(dx.adapterIndex);
	}
	for (;;)
	{
		R_SetWndParms(&wndParms);
		if (R_InitHardware(&wndParms))
			return;
		if (r_aaSamples->current.integer > 1)
		{
			Dvar_SetInt(r_aaSamples, r_aaSamples->current.integer - 1);
		}
		else if (r_displayRefresh->current.integer > 0 && wndParms.hz > 60)
		{
			Dvar_SetInt(r_displayRefresh, r_displayRefresh->current.integer - 1);
		}
		else if (r_mode->current.integer > 0 && (wndParms.displayWidth > 640 || wndParms.displayHeight > 480))
		{
			Dvar_SetInt(r_mode, r_mode->current.integer - 1);
		}
		else
		{
			for (int mode = 0; mode < 3; ++mode)
			{
				Dvar_SetInt(r_displayMode, mode);
				R_SetWndParms(&wndParms);
				if (R_InitHardware(&wndParms))
					return;
			}
			Sys_DirectXFatalError();
		}
	}
}

// Store 1401E04D0  gfx_d3d (PC)
// Moves g_gpuSwapFrame past every frame whose swap the GPU has reached: the frames' event queries that have signalled,
// failed, or aren't there.
void sub_1401E04D0()
{
	int frame = g_gpuSwapFrame;
	while (frame != data_144435C9C)
	{
		IDirect3DQuery9 *query = data_144435CA0[frame & 7];
		int data;
		if (query && query->lpVtbl->GetData(query, &data, sizeof(data), 1) == 1)  // D3DGETDATA_FLUSH; S_FALSE
		{
			if (frame == g_gpuSwapFrame)
				return;
		}
		else
		{
			_InterlockedCompareExchange((volatile long *)&g_gpuSwapFrame, frame + 1, frame);
		}
		frame = g_gpuSwapFrame;
	}
}

// Store 1401DDF80  gfx_d3d (PC)
// Notes the event query that ends the next swap frame.
void sub_1401DDF80(IDirect3DQuery9 *query)
{
	data_144435CA0[data_144435C9C & 7] = query;
	++data_144435C9C;
}

// Store 1401DF650  gfx_d3d (PC)
// Starts the front end's next swap frame once the GPU is at most two behind, and tells the frame's data which it is.
void sub_1401DF650()
{
	for (;;)
	{
		sub_1401E04D0();
		if (g_frontEndSwapFrame - g_gpuSwapFrame <= 2)
			break;
		Sleep(1);
	}
	_InterlockedIncrement((volatile long *)&g_frontEndSwapFrame);
	if (data_144440B80)
		((GfxBackEndData *)data_144440B80)->endSwapFrame = g_frontEndSwapFrame;
}

// R_FlushSwap (r_init.cpp:2059, inlined): waits until the GPU has done everything it was given.
static inline void R_FlushSwap()
{
	sub_1401FBB30();
	sub_1401FBB40();
	sub_1401B00F0();
	sub_1401FBB40();
	sub_1401FBB80();
	sub_1401E04D0();
	data_144435C9C = g_frontEndSwapFrame;
	g_gpuSwapFrame = g_frontEndSwapFrame;
}

// Store 1401DF730  gfx_d3d/r_init.cpp (IW4 PC: R_ReleaseForShutdownOrReset)
// Releases what R_CreateForInitOrReset made, with the windows' swap chains: everything a Reset or the end needs gone.
void R_ReleaseForShutdownOrReset(int arg)
{
	for (int i = 0; i < dx.windowCount; ++i)
		R_ReleaseAndClear(dx.windows[i].swapChain);
	R_ShutdownRenderTargets();
	R_ShutdownModelLighting();
	sub_1401B97D0();
	sub_140202C80(arg);
	R_DestroyDynamicBuffers();
	R_DestroyParticleCloudBuffer();
	if (!g_allocateMinimalResources)
		R_ShutdownRenderBuffers();
	if (data_144435C48)
	{
		R_FlushSwap();
		R_ReleaseAndClear(data_144435C48);
	}
	for (int i = 0; i < 32; ++i)
	{
		if (data_144435AF8[i])
			R_ReleaseAndClear(data_144435AF8[i]);
	}
	if (!g_allocateMinimalResources)
	{
		RB_FreeSunSpriteQueries();
		RB_FreeOcclusionQueries();
	}
	if (data_14442F440)
		R_ReleaseAndClear(data_14442F440);
}

// Store 1401DE2A0  gfx_d3d/r_init.cpp (IW4 PC: R_CheckLostDevice)
// Whether the device can draw. Once it can't (another program took the screen), the main thread stops everything, and
// when Direct3D will take a Reset, releases what a reset loses, resets with the window's size and makes it all again;
// false until the next call finds the device well.
bool R_CheckLostDevice()
{
	if (!dx.device)
		return false;
	if (!dx.deviceLost && R_DeviceIsUsable(R_Device()->lpVtbl->TestCooperativeLevel(R_Device())))
		return true;
	if (!Sys_IsMainThread())
	{
		dx.deviceLost = true;
		return false;
	}
	sub_14020AFB0();
	sub_1401E8DE0();
	int outerNesting = R_PopRemoteScreenUpdate();
	sub_1401F5560();
	dx.deviceLost = true;
	if (R_Device()->lpVtbl->TestCooperativeLevel(R_Device()) != (long)0x88760868)  // D3DERR_DEVICELOST: not yet
	{
		int nesting = R_PopRemoteScreenUpdate();
		sub_1401F5560();
		sub_14010E490();
		sub_1401F5560();
		R_Cinematic_BeginLostDevice();
		sub_14010B840();
		R_ResetModelLighting();
		R_ReleaseLostImages();
		sub_1401E68C0();
		R_ReleaseWorld();

		GfxWindowParms wndParms;
		D3DPRESENT_PARAMETERS d3dpp;
		memset(&wndParms, 0, sizeof(wndParms));
		wndParms.hwnd = dx.windows[0].hwnd;
		wndParms.hz = data_144432674;
		wndParms.windowMode = data_144432684;
		wndParms.displayWidth = dx.windows[0].width;
		wndParms.displayHeight = dx.windows[0].height;
		wndParms.aaSamples = r_aaSamples->current.integer;
		R_SetD3DPresentParameters(&d3dpp, &wndParms);
		R_ReleaseForShutdownOrReset(data_144431EEC);
		long hr = R_Device()->lpVtbl->Reset(R_Device(), &d3dpp);
		if (hr < 0)
			Sys_DirectXFatalError((unsigned long long)va(
				"Couldn't reset a lost Direct3D device - IDirect3DDevice9::Reset returned 0x%08x (%s)", hr,
				R_ErrorDescription(hr)));
		dx.deviceLost = false;
		if (!R_CreateForInitOrReset())
			Sys_DirectXFatalError();

		R_InitCmdBufSourceState(&gfxCmdBufSourceState, gfxCmdBufInput, 0);
		sub_140200660(R_Device());
		R_InitCmdBufState(&gfxCmdBufState);
		RB_InitSceneViewport();
		R_SetRenderTargetSize(&gfxCmdBufSourceState, 1);  // R_RENDERTARGET_FRAME_BUFFER
		R_SetRenderTarget(gfxCmdBufContext, 1);
		sub_140202B70();
		R_ReloadWorld();
		sub_1401E6A70();
		R_ReloadLostImages();
		if (!g_allocateMinimalResources)
			dx.sunSpriteSamples = RB_CalcSunSpriteSamples();
		sub_14010BA90();
		R_Cinematic_EndLostDevice();
		dx.inScene = false;
		R_PushRemoteScreenUpdate(nesting);
		R_FlushSwap();
	}
	R_PushRemoteScreenUpdate(outerNesting);
	return false;
}

// Store 1401DDFB0  gfx_d3d/r_init.cpp:3363 (the PC version, R_Init and R_InitGlobalStructs inlined)
// Starts the renderer and hands back its configuration; the render thread may use the device from here on. Without a
// sample count for the sun's visibility (the queries don't work) the occlusion queries go.
void R_BeginRegistration(vidConfig_t *vidConfigOut)
{
	Swap_Init();
	R_RegisterDvars();
	R_RegisterCmds();

	memset(data_144431D80, 0, sizeof(data_144431D80));
	memset((void *)data_14442F500, 0, 0x2580);
	memset(data_144431A84, 0, sizeof(data_144431A84));
	data_144431A80 = 1;
	RB_InitBackendGlobalStructs();
	GfxScaledPlacement *identity = (GfxScaledPlacement *)&data_14418F140;
	identity->base.quat[0] = 0.0f;
	identity->base.quat[1] = 0.0f;
	identity->base.quat[2] = 0.0f;
	identity->base.quat[3] = 1.0f;
	identity->base.origin[0] = 0.0f;
	identity->base.origin[1] = 0.0f;
	identity->base.origin[2] = 0.0f;
	identity->scale = 1.0f;
	float(*identityViewParms)[4][4] = (float(*)[4][4])data_144431D80;  // rg.identityViewParms' four matrices
	for (int i = 0; i < 4; ++i)
		MatrixIdentity44(identityViewParms[i]);
	data_144432450 = 0xFF995C3C;
	R_WarnInit();

	R_InitDrawMethod();
	R_InitGraphicsApi();
	RB_RegisterBackendAssets();
	R_InitWater();
	if (!g_allocateMinimalResources && !dx.deviceLost
		&& R_DeviceIsUsable(R_Device()->lpVtbl->TestCooperativeLevel(R_Device())))
	{
		dx.sunSpriteSamples = RB_CalcSunSpriteSamples();
		if (!dx.sunSpriteSamples)
			RB_FreeSunSpriteQueries();
	}
	memcpy(vidConfigOut, &data_144432660, 0x44);  // vidConfig, whole
	data_14442F449 = true;
	R_ReleaseThreadOwnership();
}

struct XZoneInfo
{
	const char *name;
	int allocFlags;
	int freeFlags;
};

// Store 1401DFCC0  gfx_d3d/r_init.cpp:3252 (the PC version)
// Ends the renderer: the world goes, and with destroyWindow the zones that hold its assets, everything on the device,
// the windows, the device and Direct3D itself.
void R_Shutdown(int destroyWindow)
{
	sub_1401F5560();
	data_14442F449 = false;
	if (dx.device && !dx.deviceLost)
		R_ClearAllStreamSources(&gfxCmdBufState.prim);
	sub_1401B4A10();
	sub_14001DC20();
	sub_1401C1930();
	R_ResetModelLighting();
	memset(data_14418F100, 0, 0x40);
	data_144431BB0 = nullptr;
	data_144432630 = nullptr;
	data_144432638 = nullptr;
	data_144432640 = nullptr;
	data_14442F43C = 0;
	data_144432648 = nullptr;
	g_worldDraw = nullptr;
	sub_1401E8DE0();
	sub_140202BD0(0);
	if (destroyWindow)
	{
		sub_1400CFC30();
		XZoneInfo zoneInfo;
		zoneInfo.name = nullptr;
		zoneInfo.allocFlags = 0;
		zoneInfo.freeFlags = 6;
		DB_LoadXAssets(&zoneInfo, 1, 3);
		sub_14026C910();
		sub_14010E220();
		sub_1401C4140();
		R_ReleaseForShutdownOrReset(0);
		while (dx.windowCount)
		{
			--dx.windowCount;
			if (IsWindow(dx.windows[dx.windowCount].hwnd))
				DestroyWindow(dx.windows[dx.windowCount].hwnd);
			dx.windows[dx.windowCount].hwnd = nullptr;
		}
		dx.windowCount = 0;
		if (dx.device)
			R_ReleaseAndClear(dx.device);
		if (dx.d3d9)
			R_ReleaseAndClear(dx.d3d9);
		sub_1401F54B0();
		sub_1401DD380();
	}
	R_UnregisterCmds();
}

// Store 1401B9370  gfx_d3d (PC only)
// The ambient occlusion's random rotations: each of the 4 x 4 texels the sine and cosine of a sixteenth of a half turn
// (0 to 15 of them, scattered), as half floats. The rows are taken to be 16 bytes apart (bugs.tsv B0038).
void sub_1401B9370(GfxImage *image)
{
	static const unsigned char texels[16] = {5, 7, 13, 9, 15, 0, 3, 2, 11, 1, 12, 14, 4, 8, 6, 10};
	float sines[16];
	float cosines[16];
	for (int i = 0; i < 16; ++i)
	{
		float angle = (float)i * 3.1415927f * 0.0625f;
		sines[i] = sinf(angle);
		cosines[i] = cosf(angle);
	}
	D3DLOCKED_RECT locked;
	(*(IDirect3DTexture9Vtbl **)image->texture)->LockRect(image->texture, 0, &locked, nullptr, 0);
	unsigned short *pixels = (unsigned short *)locked.pBits;
	for (int i = 0; i < 16; ++i)
	{
		pixels[2 * texels[i]] = sub_1401B8DB0(sines[i]);
		pixels[2 * texels[i] + 1] = sub_1401B8DB0(cosines[i]);
	}
	(*(IDirect3DTexture9Vtbl **)image->texture)->UnlockRect(image->texture, 0);
}
