// gfx_d3d/r_rendertarget.h: creating the render targets, as far as reconstructed.
#pragma once

#include "gfx_d3d/r_state.h"

enum FullscreenType
{
	FULLSCREEN_DISPLAY = 0,
	FULLSCREEN_MIXED = 1,
	FULLSCREEN_SCENE = 2,
};

// vidConfig (vidConfig_t), as far as read.
extern unsigned short data_144432670;  // vidConfig: a spot light's shadow map, across
extern unsigned short data_144432672;  // ... and a sun partition's
extern int data_144432660;  // vidConfig.sceneWidth
extern int data_144432664;  // vidConfig.sceneHeight
extern int data_144432668;  // vidConfig.displayWidth
extern int data_14443266C;  // vidConfig.displayHeight

extern const char *const data_14055FBA0[15];  // the render targets' names ("R_RENDERTARGET_SAVED_SCREEN" ...)

void R_InitRenderTargetImage(int imageProgType, unsigned short width, unsigned short height, int format, int usage,
	GfxRenderTarget *renderTarget);
void R_InitFullscreenRenderTargetImage(int imageProgType, FullscreenType screenType, unsigned char picmip, int format,
	int usage, GfxRenderTarget *renderTarget);

extern const dvar_t *r_floatz;
extern const dvar_t *r_ssaoStrength;
void R_InitShadowmapRenderTarget(int imageProgType, unsigned short tileRes, unsigned short tileCount,
	GfxRenderTarget *renderTarget);
void R_InitRenderTargets();
void R_ShutdownRenderTargets();
