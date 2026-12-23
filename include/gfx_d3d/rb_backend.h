// gfx_d3d/rb_backend.h: the render back end's frame, as far as reconstructed.
#pragma once

#include "gfx_d3d/r_init.h"  // g_frontEndSwapFrame, g_gpuSwapFrame, sub_1401E04D0

struct dvar_t;

// What the front end hands the back end each frame (GfxBackEndData, as far as read).
struct GfxDynamicBuffer;
struct IDirect3DIndexBuffer9;
struct GfxViewInfo
{
	char unknown0[0x14C0];
};
struct GfxBackEndData
{
	char unknown0[0x419C0];
	GfxDynamicBuffer *skinnedCacheVb;
	char unknown419C8[0x419E0 - 0x419C8];
	IDirect3DIndexBuffer9 *preTessIb;
	char unknown419E8[0x41A30 - 0x419E8];
	unsigned int viewInfoIndex;
	unsigned int viewInfoCount;
	unsigned int pipInfoCount;
	char unknown41A3C[0x41A40 - 0x41A3C];
	GfxViewInfo *viewInfo;
	const void *cmds;         // the 2D render commands, ended by one with id 0
	char unknown41A50[0x41A68 - 0x41A50];
	unsigned int frameFlags;  // drawType; bit 0: a frame to draw (not only commands), bit 1: 2D commands and a swap
	char unknown41A6C[0x41A7C - 0x41A6C];
	volatile int finishReady;  // the front end is done with the frame
	volatile int abortReady;   // ... or has given it up
};
static_assert(__builtin_offsetof(GfxBackEndData, viewInfoIndex) == 0x41A30, "GfxBackEndData::viewInfoIndex (Store)");
static_assert(__builtin_offsetof(GfxBackEndData, pipInfoCount) == 0x41A38, "GfxBackEndData::pipInfoCount (Store)");
static_assert(__builtin_offsetof(GfxBackEndData, viewInfo) == 0x41A40, "GfxBackEndData::viewInfo (Store)");
static_assert(__builtin_offsetof(GfxBackEndData, cmds) == 0x41A48, "GfxBackEndData::cmds (Store)");
static_assert(__builtin_offsetof(GfxBackEndData, finishReady) == 0x41A7C, "GfxBackEndData::finishReady (Store)");
static_assert(__builtin_offsetof(GfxBackEndData, abortReady) == 0x41A80, "GfxBackEndData::abortReady (Store)");
static_assert(__builtin_offsetof(GfxBackEndData, preTessIb) == 0x419E0, "GfxBackEndData::preTessIb (Store)");
static_assert(__builtin_offsetof(GfxBackEndData, frameFlags) == 0x41A68, "GfxBackEndData::frameFlags (Store)");

extern const GfxBackEndData *data_14418F0F8;  // backEndData
extern int data_1444324F0;                    // rg.renderHiResShot
extern int data_14442F454;                    // r_glob.backEndFrameCount
extern const dvar_t *r_texFilterDisable;
extern const dvar_t *r_texFilterMipMode;
extern const dvar_t *r_texFilterMipBias;
extern const dvar_t *r_texFilterAnisoMin;
extern const dvar_t *r_texFilterAnisoMax;
extern const dvar_t *r_scaleViewport;

bool R_CheckDvarModified(const dvar_t *dvar);
void R_SetTexFilter();
void sub_1401BC8F0();
void sub_1401C2DB0(int arg);
void RB_BeginFrame(const GfxBackEndData *data);

extern const GfxBackEndData *data_144440B80;  // the back end data being drawn
extern int data_144435C9C;                    // the frame whose GPU completion sub_1401E04D0 waits for
void sub_1401F3630();
void sub_1401F5560();
void sub_1401FBB30();
void sub_1401FBB40();
void sub_1401B00F0();
void sub_1401FBB80();
void sub_1401DE540(int force);

// A render command: its id and byte count, then its own data.
struct GfxCmdHeader
{
	unsigned short id;
	unsigned short byteCount;
};

struct GfxRenderCommandExecState
{
	const GfxCmdHeader *cmd;
};

extern int data_144431D48[];  // rg.savedScreenTimes: the scene time each saved screen was last taken at
void RB_SaveScreenCmd(GfxRenderCommandExecState *execState);
void RB_SetGammaRamp(const unsigned short *ramp);

// The back end's frame: RB_RenderCommandFrame and its parts.
struct GfxCmdBufContext;
struct GfxDrawList;
struct Material;
extern int data_144190484;           // g_inRenderCommandFrame
extern bool data_14442F44A;          // r_glob.isRenderingRemoteUpdate
extern int data_14442F44C;           // r_glob.screenUpdateNotify
extern volatile int data_14442F450;  // r_glob.remoteScreenUpdateNesting
extern const dvar_t *r_gamma;
extern const dvar_t *r_ignoreHwGamma;
extern const dvar_t *r_blacklevel;
typedef void (*RenderCommandHandler)(GfxRenderCommandExecState *execState);
extern const RenderCommandHandler RB_RenderCommandTable[];
int RB_IsFinishReady();
int RB_SwapTimeout();
void RB_InitSceneViewport();
void RB_Draw3DInternal(const GfxViewInfo *viewInfo);
void RB_Draw3DCommon();
void RB_Cinematic_UpdateFrame2();
void RB_SwapBuffers();
void Sys_RenderCompleted();
void RB_Draw3D();
void RB_CallExecuteRenderCommands();
void RB_EndFrame(unsigned int drawType);
void RB_RenderCommandFrame(const GfxBackEndData *data);

void R_DrawSurfs_Unsorted(GfxCmdBufContext context, const GfxDrawList *drawList);
void RB_DrawStretchPic(Material *material, float x, float y, float w, float h, float s0, float t0, float s1, float t1,
	unsigned int color, int statsTarget);
extern Material *data_144431AE8;  // the plain material RB_CalcSunSpriteSamples draws its square with (rgp)
unsigned int RB_CalcSunSpriteSamples();
