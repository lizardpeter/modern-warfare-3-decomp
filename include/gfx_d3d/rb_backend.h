// gfx_d3d/rb_backend.h: the render back end's frame, as far as reconstructed.
#pragma once

#include "gfx_d3d/r_init.h"  // g_frontEndSwapFrame, g_gpuSwapFrame, sub_1401E04D0

struct dvar_t;

// What the front end hands the back end each frame (GfxBackEndData, as far as read).
struct GfxBackEndData
{
	char unknown0[0x41A68];
	unsigned int frameFlags;  // bit 0: a frame to draw (not only commands)
	char unknown41A6C[0x41A80 - 0x41A6C];
	int endScene;             // the frame ends the scene (sub_1401DE540)
};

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
