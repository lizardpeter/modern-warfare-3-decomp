// gfx_d3d/r_init.h, as far as the reconstruction needs it: the main thread's frame wait (R_SyncGpu) and its state.
#pragma once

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
struct IDirect3D9;
struct D3DDISPLAYMODE
{
	unsigned int Width;
	unsigned int Height;
	unsigned int RefreshRate;
	unsigned int Format;
};

struct DxGlobals
{
	IDirect3D9 *d3d9;
	void *device;
	unsigned int adapterIndex;
	bool adapterNativeIsValid;
	int adapterNativeWidth;
	int adapterNativeHeight;
	char unknown20[0x28 - 0x20];  // adapterFullscreenWidth/Height in IW4
	unsigned int depthStencilFormat;
	unsigned int displayModeCount;
	D3DDISPLAYMODE displayModes[256];
	const char *resolutionNameTable[257];
	const char *refreshRateNameTable[257];
	char modeText[5120];
	char unknown3440[0x3550 - 0x3440];
	int multiSampleType;
	char unknown3554[0x3560 - 0x3554];
	struct IDirect3DSurface9 *singleSampleDepthStencilSurface;
	bool deviceLost;            // from a loss found until the reset: nothing may use the device
	bool inScene;               // between BeginScene and EndScene
	char unknown356A[0x356C - 0x356A];
	unsigned int targetWindowIndex;
	char unknown3570[0x35C4 - 0x3570];
	unsigned int mipBias;  // a float's bits, for D3DSAMP_MIPMAPLODBIAS (R_HW_ForceSamplerState)
	struct IDirect3DQuery9 *swapFence;  // the event query issued after the last Present (RB_SwapTimeout)
};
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
