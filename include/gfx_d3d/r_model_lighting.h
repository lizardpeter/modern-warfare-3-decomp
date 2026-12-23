// gfx_d3d/r_model_lighting.h: lighting models, as far as reconstructed.
#pragma once

#include "gfx_d3d/r_state.h"

extern float data_144440680;  // modelLightGlob: 1 over the lighting texture's height

void sub_1401EA350(const unsigned int *groundLighting, GfxCmdBufSourceState *source);
void R_SetModelLightingCoordsForSource(unsigned int lightingHandle, GfxCmdBufSourceState *source);
