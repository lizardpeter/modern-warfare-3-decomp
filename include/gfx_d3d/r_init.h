// gfx_d3d/r_init.h, as far as the reconstruction needs it: the device's life, the display modes and the main thread's
// frame wait (R_SyncGpu).
#pragma once

#include <windows.h>

#include "gfx_d3d/d3d9_device.h"

// Frame counters: the front end (main thread) hands frames to the back end; the GPU's progress is read back from
// event queries (sub_1401E04D0). Another thread advances them, so they are read fresh each time.
extern volatile int g_frontEndSwapFrame;
extern volatile int g_gpuSwapFrame;
extern int g_maxFpsWaitTime;          // Com_Frame's com_maxfps wait in ms, consumed by R_SyncGpu
extern int g_waitRendererTime;        // the millisecond R_FinishWaitRenderer waits for
extern int g_beginSmpFrameTime;
extern int g_beginSmpFrameTimeValid;
extern int g_prevBeginSmpFrameTime;
extern int g_renderCompleteTime;
extern int g_sceneUpdateSound;        // scene.updateSound
extern double msecPerRawTimerTick;

typedef int (*WorkCallback)(unsigned long long deadlineTsc);

extern unsigned int Sys_Milliseconds();
bool R_CheckLostDevice();
void sub_1401E04D0();                 // advances g_gpuSwapFrame past the frames whose event queries have signalled
int Sys_IsRendererReady2();
void CL_UpdateSound();
void R_ProcessWorkerCmdsWithTimeout(int (*finished)(), int processWhileWaiting);
int R_FinishGpuSync();
int R_FinishWaitRenderer();

void R_SyncGpu(WorkCallback workCallback);
void R_RenderBegin();
void R_RenderCompleted();
void R_SetColorMappings();

// The display modes (R_EnumDisplayModes): IW4's DxGlobals at its Store offsets, as far as they're known.
struct D3DDISPLAYMODE
{
	unsigned int Width;
	unsigned int Height;
	unsigned int RefreshRate;
	unsigned int Format;
};

// A window the device draws in (GfxWindowTarget).
struct GfxWindowTarget
{
	HWND hwnd;
	IDirect3DSwapChain9 *swapChain;
	int width;
	int height;
};

struct DxGlobals
{
	IDirect3D9 *d3d9;
	void *device;
	unsigned int adapterIndex;
	bool adapterNativeIsValid;
	int adapterNativeWidth;
	int adapterNativeHeight;
	unsigned int adapterFullscreenWidth;   // the desktop's mode when the device was made
	unsigned int adapterFullscreenHeight;
	unsigned int depthStencilFormat;
	unsigned int displayModeCount;
	D3DDISPLAYMODE displayModes[256];
	const char *resolutionNameTable[257];
	const char *refreshRateNameTable[257];
	char modeText[5120];
	char unknown3440[0x3550 - 0x3440];
	int multiSampleType;
	int multiSampleQuality;
	unsigned int sunSpriteSamples;  // how many samples RB_CalcSunSpriteSamples' square has
	char unknown355C[4];
	struct IDirect3DSurface9 *singleSampleDepthStencilSurface;
	bool deviceLost;            // from a loss found until the reset: nothing may use the device
	bool inScene;               // between BeginScene and EndScene
	char unknown356A[0x356C - 0x356A];
	unsigned int targetWindowIndex;
	int windowCount;
	GfxWindowTarget windows[1];
	char unknown3590[0x35C4 - 0x3590];  // the event queries and frame counters below
	unsigned int mipBias;  // a float's bits, for D3DSAMP_MIPMAPLODBIAS (R_HW_ForceSamplerState)
	struct IDirect3DQuery9 *swapFence;  // the event query issued after the last Present (RB_SwapTimeout)
};
static_assert(__builtin_offsetof(DxGlobals, adapterFullscreenWidth) == 0x20, "DxGlobals::adapterFullscreenWidth (Store)");
static_assert(__builtin_offsetof(DxGlobals, sunSpriteSamples) == 0x3558, "DxGlobals::sunSpriteSamples (Store)");
static_assert(__builtin_offsetof(DxGlobals, deviceLost) == 0x3568, "DxGlobals::deviceLost (Store)");
static_assert(__builtin_offsetof(DxGlobals, windows) == 0x3578, "DxGlobals::windows (Store)");
static_assert(__builtin_offsetof(DxGlobals, displayModeCount) == 0x2C, "DxGlobals::displayModeCount (Store)");
static_assert(__builtin_offsetof(DxGlobals, resolutionNameTable) == 0x1030, "DxGlobals::resolutionNameTable");
static_assert(__builtin_offsetof(DxGlobals, refreshRateNameTable) == 0x1838, "DxGlobals::refreshRateNameTable");
static_assert(__builtin_offsetof(DxGlobals, modeText) == 0x2040, "DxGlobals::modeText (Store)");
static_assert(__builtin_offsetof(DxGlobals, mipBias) == 0x35C4, "DxGlobals::mipBias (Store)");
static_assert(__builtin_offsetof(DxGlobals, swapFence) == 0x35C8, "DxGlobals::swapFence (Store)");
static_assert(__builtin_offsetof(DxGlobals, multiSampleType) == 0x3550, "DxGlobals::multiSampleType (Store)");
static_assert(__builtin_offsetof(DxGlobals, singleSampleDepthStencilSurface) == 0x3560, "singleSampleDepthStencilSurface");
static_assert(__builtin_offsetof(DxGlobals, inScene) == 0x3569, "DxGlobals::inScene (Store)");

extern DxGlobals dx;

struct dvar_t;
extern const dvar_t *r_mode;
extern const dvar_t *r_displayRefresh;

int R_CompareDisplayModes(const void *a, const void *b);
int R_CompareRefreshRates(const void *a, const void *b);
void R_EnumDisplayModes(unsigned int adapterIndex);

// Everything that lives in the default pool, made again after a device reset.
struct GfxImage;
struct IDirect3DQuery9;
extern bool g_allocateMinimalResources;
extern bool data_14442F439;                 // the device can do screen-space ambient occlusion
extern GfxImage *data_1441909F0;            // $random_rotations
extern int data_144435BF8;
extern bool data_144435C50;
extern IDirect3DQuery9 *data_144435C48;     // an event query
extern IDirect3DQuery9 *data_144435AF8[32]; // event queries
extern IDirect3DQuery9 *data_14442F440;     // gfxAssets.pixelCountQuery
void R_InitRenderTargets();
void R_InitRenderBuffers();
void sub_1401B9370(GfxImage *image);
void sub_1401B9600();
bool R_CreateForInitOrReset();

// Shows the DirectX failure message box and exits (Store 14033ABE0). It takes nothing, as IW4's; some callers leave
// the HRESULT or a formatted failure message in the first argument register, and their reconstructions pass it.
void Sys_DirectXFatalError(unsigned long long ignored = 0);

// What a device is made for (GfxWindowParms).
struct GfxWindowParms
{
	HWND hwnd;
	int hz;
	int windowMode;  // r_displayMode: 0 full screen, 1 a window without a border, 2 a window
	int x;
	int y;
	float aspectRatio;
	unsigned short spotShadowmapSize;
	unsigned short sunShadowmapSize;
	int sceneWidth;
	int sceneHeight;
	int displayWidth;
	int displayHeight;
	int aaSamples;
};
static_assert(__builtin_offsetof(GfxWindowParms, sceneWidth) == 0x20, "GfxWindowParms::sceneWidth (Store)");
static_assert(__builtin_offsetof(GfxWindowParms, aaSamples) == 0x30, "GfxWindowParms::aaSamples (Store)");
static_assert(sizeof(GfxWindowParms) == 0x38, "GfxWindowParms (Store)");

// _com_error, the comutil error object R_ErrorDescription asks for an HRESULT's text.
struct ComError
{
	const void *vftable;
	long hresult;
	IUnknownVtbl **errorInfo;  // IErrorInfo
	char *message;             // LocalAlloc's
};
static_assert(sizeof(ComError) == 0x20, "_com_error (Store)");
extern const char data_140497588[];  // _com_error's vftable
ComError *sub_1401DDE10(ComError *error, unsigned int flags);
void sub_14043AD38(void *memory, size_t size);  // operator delete
extern char data_144435CF0[0x400];              // R_ErrorDescription's text
int sprintf_s(char *buffer, size_t size, const char *format, ...);
int Com_sprintf(char *dest, int size, const char *format, ...);

extern IDirect3DQuery9 *data_144435CA0[8];  // the last frames' swap queries, by frame
void sub_1401DDF80(IDirect3DQuery9 *query);
void sub_1401DF650();

extern const dvar_t *r_displayMode;
extern const dvar_t *r_vsync;
extern const dvar_t *r_aaSamples;
extern const dvar_t *r_aaMaxQuality;
extern const dvar_t *r_rendererPreference;
extern const dvar_t *developer;

long R_CreateDeviceInternal(HWND hwnd, unsigned int behavior, D3DPRESENT_PARAMETERS *d3dpp);
void R_SetD3DPresentParameters(D3DPRESENT_PARAMETERS *d3dpp, const GfxWindowParms *wndParms);
unsigned int R_GetDepthStencilFormat(unsigned int renderTargetFormat);
void R_StoreDirect3DCaps(unsigned int adapterIndex);
unsigned int sub_1401C2C00(const D3DCAPS9 *caps);  // the renderers the device can run, a bit each (always the first)
void R_SetWndParms(GfxWindowParms *wndParms);
bool R_InitHardware(GfxWindowParms *wndParms);
void R_InitGraphicsApi();
void R_ReleaseForShutdownOrReset(int arg);
struct vidConfig_t;
void R_BeginRegistration(vidConfig_t *vidConfigOut);
void R_Shutdown(int destroyWindow);
int Dvar_GetInt(const char *dvarName);
void Dvar_SetInt(const dvar_t *dvar, int value);

// Ending the frame's work before the device goes (IW4's names where the code is the same).
void Sys_EnterCriticalSection(int critSect);
void Sys_LeaveCriticalSection(int critSect);
bool Sys_IsMainThread();
void sub_14020AFB0();                          // waits for the render workers
int R_PopRemoteScreenUpdate();                 // ends the remote screen updates and returns how many there were
void R_PushRemoteScreenUpdate(int nesting);    // starts that many again
void sub_1401F5560();                          // R_SyncRenderThread
void sub_140288EE0();                          // has the render thread stop, and waits until it has
extern HANDLE data_144B91400;                  // its events (names.tsv)
extern HANDLE data_144B91408;
extern HANDLE data_144B91418;
extern HANDLE data_144B913F0;
void sub_1403014A0();                          // lets go of the screen before an error's message box
void sub_1401FBB30();
void sub_1401FBB40();
void sub_1401B00F0();
void sub_1401FBB80();
void sub_1401E8DE0();
void sub_14010E490();
void sub_14010B840();
void sub_14010BA90();
void R_Cinematic_BeginLostDevice();
void R_Cinematic_EndLostDevice();
void R_ResetModelLighting();
void R_ReleaseLostImages();
void R_ReloadLostImages();
void sub_1401E68C0();                          // releases the shaders and vertex declarations
void sub_1401E6A70();                          // makes them again
void R_ReleaseWorld();
void R_ReloadWorld();
void RB_InitSceneViewport();
void sub_140202B70();
void sub_140202BD0(int arg);
void R_ShutdownRenderTargets();
void R_ShutdownModelLighting();
void sub_1401B97D0();
void sub_140202C80(int arg);
void R_DestroyDynamicBuffers();
void R_DestroyParticleCloudBuffer();
void R_ShutdownRenderBuffers();
void RB_FreeOcclusionQueries();
void RB_FreeSunSpriteQueries();
unsigned int RB_CalcSunSpriteSamples();
void R_InitImages();
void Material_Init();
void sub_1401E2310();
void sub_1401D9440();
void Swap_Init();
void R_RegisterDvars();
void R_RegisterCmds();
void R_UnregisterCmds();
void RB_InitBackendGlobalStructs();
void MatrixIdentity44(float (*out)[4]);
void R_WarnInit();
void R_InitDrawMethod();
void RB_RegisterBackendAssets();
void R_InitWater();
void R_ReleaseThreadOwnership();
void sub_1401B4A10();
void sub_14001DC20();
void sub_1401C1930();
void sub_1400CFC30();
void sub_14026C910();
void sub_14010E220();
void sub_1401C4140();
void sub_1401F54B0();
void sub_1401DD380();
struct XZoneInfo;
void DB_LoadXAssets(XZoneInfo *zoneInfo, unsigned int zoneCount, int sync);

extern int data_144432674;             // vidConfig.displayFrequency
extern int data_144432684;             // vidConfig's window mode
extern int data_144432694;             // vidConfig.maxTextureSize
extern bool data_1444326A0;            // vidConfig.deviceSupportsGamma
extern int data_144431EEC;             // rg.frontEndFrameCount
extern bool data_14442F418;            // gfxMetrics.hasAnisotropicMinFilter
extern bool data_14442F419;            // gfxMetrics.hasAnisotropicMagFilter
extern unsigned int data_14442F41C;    // gfxMetrics.maxAnisotropy
extern int data_14442F420;             // gfxMetrics.maxClipPlanes
extern bool data_14442F437;            // gfxMetrics.hasTransparencyMsaa
extern unsigned int data_14442F428;    // gfxMetrics.shadowmapFormatPrimary
extern unsigned int data_14442F42C;    // gfxMetrics.shadowmapFormatSecondary
extern int data_14442F430;             // gfxMetrics.shadowmapBuildTechType
extern unsigned char data_14442F434;   // gfxMetrics.shadowmapSamplerState
extern bool data_14442F449;            // r_glob.startedRenderThread
extern unsigned char data_144431D80[0x8B0];  // rg
extern unsigned char data_144431A84[0x2FC];  // rgp after its first member
extern int data_144431A80;                   // rgp.needSortMaterials
extern unsigned int data_144432450;          // rg.colorFacebookBlue
// The world the front end draws from, by its parts (with rgp.world and g_worldDraw).
extern void *data_144432630;
extern void *data_144432638;
extern void *data_144432640;
extern void *data_144432648;
extern int data_14442F43C;
unsigned short sub_1401B8DB0(float value);  // a float as a half float
