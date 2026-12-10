// gfx_d3d/r_state.h: the device's render states from a material's state bits, as far as reconstructed.
#pragma once

#include "gfx_d3d/d3d9_device.h"

// Direct3D 9's values for the state bits' fields (r_state_utils.cpp in the reference).
extern const unsigned int s_cullTable[4];
extern const unsigned int s_blendTable[12];
extern const unsigned int s_blendOpTable[6];
extern const unsigned int s_depthTestTable[4];
extern const unsigned int s_stencilOpTable[8];
extern const unsigned int s_stencilFuncTable[8];

void R_HW_SetFrontStencilOp(IDirect3DDevice9 *device, unsigned int pass, unsigned int fail, unsigned int zfail);
void R_HW_SetBackStencilOp(IDirect3DDevice9 *device, unsigned int pass, unsigned int fail, unsigned int zfail);
void R_ForceSetPolygonOffset(IDirect3DDevice9 *device, unsigned int stateBits1);
void sub_140200340(IDirect3DDevice9 *device, const unsigned int *stateBits);
