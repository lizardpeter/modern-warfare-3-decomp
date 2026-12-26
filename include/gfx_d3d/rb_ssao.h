// Post-processing helpers used by the Store's screen-space ambient occlusion passes.
#pragma once

#include "gfx_d3d/rb_draw3d.h"

void RB_DrawFullScreenColoredQuad(Material *material, float s0, float t0, float s1, float t1, unsigned int color);
void RB_FullScreenFilter(Material *material);
void R_SetRenderSourceSize(GfxCmdBufSourceState *source, const GfxRenderTarget *target);
void RB_GaussianFilterImage(float radius, int source, int destination, const GfxViewInfo *viewInfo);

extern const dvar_t *r_ssaoStrength;
extern const dvar_t *r_ssaoPower;
extern const dvar_t *r_ssaoBlurRadius;
extern const dvar_t *r_ssaoDownsample;
extern const dvar_t *r_ssaoDebug;
extern const char *data_140557168[];  // r_ssao names
extern const char *data_140557188[];  // r_ssaoDebug names
extern const GfxImage *data_144431AC8;  // rgp's random rotations image
extern Material *data_144431B88;       // displays FloatZ
extern Material *data_144431C38[9];    // the calculation, application and depth downsampling materials

void sub_1401B9690();  // register the dvars
void sub_1401B9290(const GfxViewInfo *viewInfo, const char *name);
void sub_1401B91B0(const GfxViewInfo *viewInfo);
void sub_1401B90F0(const GfxViewInfo *viewInfo);
void sub_1401B8E80(const GfxViewInfo *viewInfo);
