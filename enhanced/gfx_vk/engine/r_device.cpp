// Vulkan's versions of gfx_d3d/r_init.cpp's functions around the device's life (engine.h): starting it on the game's window,
// what it can do, and ending it. The originals are in src/gfx_d3d/r_init.cpp; what isn't about Direct3D is theirs, line for
// line. dx.device holds VkRenderer_Device's token, and dx.d3d9 stays null.

#include <windows.h>

#include <string.h>

#include "engine.h"
#include "vk_hdr.h"
#include "r_latency.h"
#include "vk_latch.h"
#include "vk_platform.h"
#include "vk_pipelines.h"
#include "window.h"
#include "client_mp/client_mp.h"
#include "gfx_d3d/r_buffers.h"
#include "gfx_d3d/r_draw_bsp.h"
#include "gfx_d3d/r_draw_staticmodel.h"
#include "gfx_d3d/r_image.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_material.h"
#include "gfx_d3d/r_model_lighting.h"
#include "gfx_d3d/r_rendertarget.h"
#include "gfx_d3d/rb_backend.h"
#include "gfx_d3d/rb_shadow.h"
#include "gfx_d3d/rb_tess.h"
#include "qcommon/dvar.h"
#include "universal/q_shared.h"

static char s_whyNot[256];  // why the last start failed, for the player when no setting works

static void ReleaseQuery(IDirect3DQuery9 *&query)
{
	if (query)
		VkQuery_Release(VkQueryOf(query));
	query = nullptr;
}

// For R_SetD3DPresentParameters (Store 1401DF920). Which sample counts there are is only known once Vulkan runs, so what is
// asked for goes on as it is, and R_CreateDeviceInternal's version lowers it.
extern "C" void Vk_R_SetD3DPresentParameters(D3DPRESENT_PARAMETERS *d3dpp, const GfxWindowParms *wndParms)
{
	dx.multiSampleType = wndParms->aaSamples > 1 ? wndParms->aaSamples : 0;
	dx.multiSampleQuality = 0;
	memset(d3dpp, 0, sizeof(*d3dpp));
	d3dpp->BackBufferWidth = wndParms->displayWidth;
	d3dpp->BackBufferHeight = wndParms->displayHeight;
	d3dpp->BackBufferFormat = 0x15;  // D3DFMT_A8R8G8B8
	d3dpp->BackBufferCount = 1;
	d3dpp->MultiSampleType = dx.multiSampleType;
	d3dpp->SwapEffect = 1;  // D3DSWAPEFFECT_DISCARD
	d3dpp->AutoDepthStencilFormat = dx.depthStencilFormat;
	d3dpp->PresentationInterval = r_vsync->current.enabled ? 1 : 0x80000000;  // ONE, IMMEDIATE
	d3dpp->hDeviceWindow = wndParms->hwnd;
	d3dpp->Windowed = wndParms->windowMode != 0;
	d3dpp->FullScreen_RefreshRateInHz = wndParms->windowMode ? 0 : wndParms->hz;
}

// For R_CreateDeviceInternal (Store 1401DE670). One try: Vulkan has nothing that gets better by waiting, as a Direct3D device
// had while another program held the screen.
extern "C" long Vk_R_CreateDeviceInternal(HWND hwnd, unsigned int behavior, D3DPRESENT_PARAMETERS *d3dpp)
{
	(void)behavior;
	VkRendererParms parms = {};
	parms.window = hwnd;
	parms.width = d3dpp->BackBufferWidth;
	parms.height = d3dpp->BackBufferHeight;
	parms.d3dFormat = d3dpp->BackBufferFormat;
	parms.fullscreen = !d3dpp->Windowed;
	parms.vsync = d3dpp->PresentationInterval == 1;
	const char *error;
	u32 samples = d3dpp->MultiSampleType;
	bool started = VkRenderer_Start(&parms, &error);
	if (started)
	{
		// the count asked for, or the next lower one the GPU has
		while (samples > 1 && !VkRenderer_SampleCount(samples))
			samples--;
		dx.multiSampleType = d3dpp->MultiSampleType = parms.multiSampleType = samples > 1 ? samples : 0;
		started = !parms.multiSampleType || VkRenderer_Reset(&parms, &error);
		if (!started)
			VkRenderer_Stop();
	}
	if (!started)
	{
		I_strncpyz(s_whyNot, error, sizeof(s_whyNot));
		return (long)0x8876086A;  // D3DERR_NOTAVAILABLE
	}
	dx.device = VkRenderer_Device();
	if (VkHdr_Wanted())
		VkHdrMonitor_Update(hwnd);
	VkPipelines_Start(VkRenderer_SampleCount(dx.multiSampleType), VkHdr_Expected());
	// the monitor's mode while the game shows, for its pixels' shape: in full screen the game's own, as Direct3D had set it
	// by now
	if (parms.fullscreen || !VkWindow_DesktopSize(hwnd, &dx.adapterFullscreenWidth, &dx.adapterFullscreenHeight))
	{
		dx.adapterFullscreenWidth = d3dpp->BackBufferWidth;
		dx.adapterFullscreenHeight = d3dpp->BackBufferHeight;
	}
	if (parms.fullscreen)
		VkWindow_SetFullscreen(hwnd, parms.width, parms.height, d3dpp->FullScreen_RefreshRateInHz);
	char text[384];
	Com_sprintf(text, sizeof(text), "Vulkan: %s, %ux%u, %s, %u sample(s), %s\n", gfxVk.properties.deviceName, parms.width,
		parms.height, parms.fullscreen ? "full screen" : "in a window", samples > 1 ? samples : 1,
		gfxVk.swap.presentMode == VK_PRESENT_MODE_IMMEDIATE_KHR ? "shown at once"
		: gfxVk.swap.presentMode == VK_PRESENT_MODE_MAILBOX_KHR ? "shown at the next refresh, never waiting" : "V-Sync");
	GfxVkPlatform_Log(text);
	return 0;
}

// For R_StoreDirect3DCaps (Store 1401DFEB0). What Direct3D 9 says of every graphics card Vulkan 1.3 runs on; the engine's
// other paths were for cards without it. Shadow maps are depth textures read with comparison, drawn without colour.
extern "C" void Vk_R_StoreDirect3DCaps(unsigned int adapterIndex)
{
	(void)adapterIndex;
	r_vkModelInstancing = Dvar_RegisterBool("r_vkModelInstancing", true, DVAR_ARCHIVE,
		"Vulkan: draw the copies of a map model that are seen together in one draw");
	Dvar_SetInt(r_rendererInUse, 0);  // GFX_RENDERER_SHADER_3, the only one
	data_144432698 = 16;              // the pixel shader's samplers
	data_14443269C = 4;               // the vertex shader's
	data_144432694 = 16384;           // the largest texture
	data_1444326A0 = true;            // a gamma ramp in full screen
	data_14442F420 = 6;               // clip planes
	data_14442F418 = true;            // anisotropic minification
	data_14442F419 = true;            // and magnification
	data_14442F41C = 16;
	g_slopeScaleDepthBias = true;
	data_14442F436 = true;            // cube maps with mipmaps
	data_14442F437 = false;           // 'SSAA', a driver's hidden switch for multisampled alpha tests
	data_14442F438 = true;            // vertex shaders read A32B32G32R32F
	data_14442F439 = true;            // G16R16F textures
	data_14442F428 = 0x4B;            // D3DFMT_D24S8
	data_14442F42C = 0x4C4C554E;      // 'NULL': no colour (Vk_R_InitShadowmapRenderTarget)
	data_14442F430 = 2;
	data_14442F424 = true;
	data_14442F434 = 0x62;
}

// The window's place besides what the original gives it (window.h).
static void SetWndParms(GfxWindowParms *wndParms)
{
	R_SetWndParms(wndParms);
	if (wndParms->windowMode != 2)
		VkWindow_Place(&wndParms->x, &wndParms->y);
}

// For R_InitGraphicsApi (Store 1401DF000).
extern "C" void Vk_R_InitGraphicsApi()
{
	if (dx.device)
	{
		R_InitImages();
		Material_Init();
		sub_1401E2310();
		sub_1401D9440();
		return;
	}
	dx.adapterIndex = 0;
	R_StoreDirect3DCaps(0);
	R_EnumDisplayModes(0);
	GfxWindowParms wndParms;
	for (;;)
	{
		SetWndParms(&wndParms);
		if (R_InitHardware(&wndParms))
		{
			VkWindow_Made(wndParms.hwnd);
			return;
		}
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
				SetWndParms(&wndParms);
				if (R_InitHardware(&wndParms))
				{
					VkWindow_Made(wndParms.hwnd);
					return;
				}
			}
			GfxVkPlatform_Fatal(s_whyNot);  // the original's box can only say that DirectX failed
		}
	}
}

// For R_CheckLostDevice (Store 1401DE2A0). Vulkan's device isn't lost to another program, and a GPU that stops working ends
// the game where that is found. What is left of it is the switch into and out of full screen, on the main thread with the
// render thread stopped as the original stopped it for a reset; false then too, until the next call.
extern "C" bool Vk_R_CheckLostDevice()
{
	if (!dx.device)
		return false;
	if (!Sys_IsMainThread() || !dx.windowCount)
		return true;
	HWND window = dx.windows[0].hwnd;
	VkWindow_KeepPlace(window);
	if (VkHdr_Wanted())
		VkHdrMonitor_Update(window);
	VkPipelines_SetHdr(VkHdr_Expected());
	if (!VkWindow_NeedsUpdate())
		return true;
	const int nesting = R_PopRemoteScreenUpdate();
	sub_1401F5560();
	VkWindow_Update();
	RECT client;
	if (GetClientRect(window, &client) && client.right > 0 && client.bottom > 0)
	{
		// the menus' cursor is read in the window's pixels: the monitor's, which may not have taken the game's mode
		cls.windowWidth = client.right;
		cls.windowHeight = client.bottom;
	}
	R_PushRemoteScreenUpdate(nesting);
	return false;
}

// For sub_140288EE0, where the main thread waits for the render thread to stop: it answers its windows' messages meanwhile.
extern "C" void Vk_sub_140288EE0()
{
	VkWindow_Wait(data_144B91408);
	ResetEvent(data_144B91400);
	SetEvent(data_144B91418);
	VkWindow_Wait(data_144B913F0);
}

// For sub_1403014A0, with which an error on its way to a message box lets go of the screen. The original takes the window
// off the screen only when it finds it by a title it doesn't have (bugs.tsv B0065), and resets the primary monitor alone.
extern "C" void Vk_sub_1403014A0()
{
	VkWindow_GiveBack();
}

// For R_ReleaseForShutdownOrReset (Store 1401DF730).
extern "C" void Vk_R_ReleaseForShutdownOrReset(int arg)
{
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
		// R_FlushSwap
		sub_1401FBB30();
		sub_1401FBB40();
		sub_1401B00F0();
		sub_1401FBB40();
		sub_1401FBB80();
		sub_1401E04D0();
		data_144435C9C = g_frontEndSwapFrame;
		g_gpuSwapFrame = g_frontEndSwapFrame;
		ReleaseQuery(data_144435C48);
	}
	for (IDirect3DQuery9 *&query : data_144435AF8)
		ReleaseQuery(query);
	if (!g_allocateMinimalResources)
	{
		RB_FreeSunSpriteQueries();
		RB_FreeOcclusionQueries();
	}
	ReleaseQuery(data_14442F440);
}

// For R_BeginRegistration (Store 1401DDFB0).
extern "C" void Vk_R_BeginRegistration(vidConfig_t *vidConfigOut)
{
	Swap_Init();
	R_RegisterDvars();
	VkHdr_RegisterDvars();
	VkPipelines_RegisterDvars();
	Vk_RegisterLatencyDvars();
	VkLatch_RegisterDvars();
	R_RegisterCmds();

	memset(data_144431D80, 0, sizeof(data_144431D80));
	memset((void *)data_14442F500, 0, 0x2580);
	memset(data_144431A84, 0, sizeof(data_144431A84));
	data_144431A80 = 1;
	RB_InitBackendGlobalStructs();
	GfxScaledPlacement *identity = (GfxScaledPlacement *)&data_14418F140;
	memset(identity, 0, sizeof(*identity));
	identity->base.quat[3] = 1.0f;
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
	if (!g_allocateMinimalResources)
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

// For R_Shutdown (Store 1401DFCC0).
extern "C" void Vk_R_Shutdown(int destroyWindow)
{
	sub_1401F5560();
	data_14442F449 = false;
	if (dx.device)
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
		// the swap chain goes before the window it is on; textures and buffers still held lose their memory here, and
		// releasing them later only frees what stands for them
		VkWindow_SetFullscreen(nullptr, 0, 0, 0);
		if (dx.windowCount)
			VkWindow_Ends(dx.windows[0].hwnd);
		if (dx.device)
		{
			VkRenderer_WaitIdle();
			Vk_ShutdownLatency();
			VkDraw_Shutdown();
			VkRenderer_Stop();
			dx.device = nullptr;
		}
		while (dx.windowCount)
		{
			--dx.windowCount;
			if (IsWindow(dx.windows[dx.windowCount].hwnd))
				DestroyWindow(dx.windows[dx.windowCount].hwnd);
			dx.windows[dx.windowCount].hwnd = nullptr;
		}
		dx.windowCount = 0;
		sub_1401F54B0();
		sub_1401DD380();
	}
	R_UnregisterCmds();
}

// ---- the frames the GPU has reached -------------------------------------------------------------------------
// For sub_1401E04D0. Any thread's.
extern "C" void Vk_sub_1401E04D0()
{
	VkWindow_AnswerMessages();  // the main thread's loops wait here for the render thread
	int frame = g_gpuSwapFrame;
	while (frame != data_144435C9C)
	{
		IDirect3DQuery9 *query = data_144435CA0[frame & 7];
		int data;
		if (query && VkQuery_GetData(VkQueryOf(query), &data, sizeof(data), 1) == 1)  // D3DGETDATA_FLUSH; S_FALSE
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

// For sub_1401DF650, into which the compiler put sub_1401E04D0.
extern "C" void Vk_sub_1401DF650()
{
	Vk_LatencyHandsOver();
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
	Vk_LatencyHandedOver(g_frontEndSwapFrame);
}

// For sub_1401B00F0.
extern "C" void Vk_sub_1401B00F0()
{
	VkQuery_Issue(VkQueryOf(data_144435C48), 1);  // D3DISSUE_END
	data_144435C50 = true;
}

// For sub_1401FBB40.
extern "C" void Vk_sub_1401FBB40()
{
	if (!data_144435C50)
		return;
	while (VkQuery_GetData(VkQueryOf(data_144435C48), nullptr, 0, 1) == 1)
	{
		if (!data_144435C50)
			return;
	}
	data_144435C50 = false;
}

// For R_AvailableTextureMemory (Store 140208960): the graphics card's own memory in megabytes, at most what Direct3D 9 could
// say (4 GB less one), less the 16 the original leaves the desktop.
extern "C" unsigned int Vk_R_AvailableTextureMemory()
{
	VkDeviceSize bytes = 0;
	for (u32 i = 0; i < gfxVk.memory.memoryHeapCount; i++)
		if (gfxVk.memory.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT && gfxVk.memory.memoryHeaps[i].size > bytes)
			bytes = gfxVk.memory.memoryHeaps[i].size;
	const VkDeviceSize megabytes = bytes >> 20;
	return megabytes > 4095 ? 4095 - 16 : megabytes > 16 ? (unsigned int)megabytes - 16 : 0;
}
