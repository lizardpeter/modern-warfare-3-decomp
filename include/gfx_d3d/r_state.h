// gfx_d3d/r_state.h: the device's render states from a material's state bits, as far as reconstructed.
#pragma once

#include "gfx_d3d/d3d9_device.h"

struct dvar_t;

// The command buffer state, as far as the reconstruction reads it (the Store's x64 offsets; the Xbox 360 reference
// has the same fields in the same order at its own).
struct GfxCmdBufState
{
	char unknown0[0x110];
	IDirect3DDevice9 *device;  // prim.device
	char unknown118[0xB90 - 0x118];
	unsigned char alphaRef;
	unsigned int refStateBits[2];
	unsigned int activeStateBits[2];
};
static_assert(__builtin_offsetof(GfxCmdBufState, device) == 0x110, "GfxCmdBufState::prim.device (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, alphaRef) == 0xB90, "GfxCmdBufState::alphaRef (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, refStateBits) == 0xB94, "GfxCmdBufState::refStateBits (Store)");
static_assert(__builtin_offsetof(GfxCmdBufState, activeStateBits) == 0xB9C, "GfxCmdBufState::activeStateBits");

extern const dvar_t *r_polygonOffsetScale;
extern const dvar_t *r_polygonOffsetBias;
extern const dvar_t *r_polygonOffsetBiasMult;
extern bool g_slopeScaleDepthBias;  // the device can do D3DRS_SLOPESCALEDEPTHBIAS (gfxMetrics.slopeScaleDepthBias)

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
unsigned int R_HW_SetSamplerState(IDirect3DDevice9 *device, unsigned int sampler, unsigned int samplerState,
	unsigned int oldSamplerState);
void R_HW_ForceSamplerState(IDirect3DDevice9 *device, unsigned int sampler, unsigned int samplerState);
void R_HW_SetBlend(IDirect3DDevice9 *device, bool blendWasEnabled, unsigned int changedBits, unsigned int stateBits0);
void R_ChangeState_0(GfxCmdBufState *state, unsigned int stateBits0);
void R_ChangeState_1(GfxCmdBufState *state, unsigned int stateBits1);
void sub_140200340(IDirect3DDevice9 *device, const unsigned int *stateBits);
