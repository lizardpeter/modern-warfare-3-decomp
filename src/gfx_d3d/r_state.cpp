// gfx_d3d/r_state.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_state.h"

static inline void SetRenderState(IDirect3DDevice9 *device, unsigned int state, unsigned int value)
{
	device->lpVtbl->SetRenderState(device, state, value);
}

// Store 140200090  gfx_d3d/r_state.cpp
void R_HW_SetFrontStencilOp(IDirect3DDevice9 *device, unsigned int pass, unsigned int fail, unsigned int zfail)
{
	SetRenderState(device, D3DRS_STENCILPASS, s_stencilOpTable[pass]);
	SetRenderState(device, D3DRS_STENCILFAIL, s_stencilOpTable[fail]);
	SetRenderState(device, D3DRS_STENCILZFAIL, s_stencilOpTable[zfail]);
}

// Store 1401FFEC0  gfx_d3d/r_state.cpp
void R_HW_SetBackStencilOp(IDirect3DDevice9 *device, unsigned int pass, unsigned int fail, unsigned int zfail)
{
	SetRenderState(device, D3DRS_CCW_STENCILPASS, s_stencilOpTable[pass]);
	SetRenderState(device, D3DRS_CCW_STENCILFAIL, s_stencilOpTable[fail]);
	SetRenderState(device, D3DRS_CCW_STENCILZFAIL, s_stencilOpTable[zfail]);
}

// Store 140200340  gfx_d3d/r_state.cpp (PC only: the Xbox 360 reference sets its states through D3DTag collections)
// Sets every render state a material's two state words describe, whatever the device had: colour write mask, alpha
// test, cull, fill, blend (colour and alpha separately), sRGB write, depth write, test and function, polygon offset,
// stencil enable, both faces' stencil ops and functions. A one-sided stencil (bit 7 of the second word clear) gives
// the back face the front face's fields.
void sub_140200340(IDirect3DDevice9 *device, const unsigned int *stateBits)
{
	unsigned int bits0 = stateBits[0];
	SetRenderState(device, D3DRS_COLORWRITEENABLE, ((bits0 & 0x8000000) ? 7u : 0u) | (bits0 >> 25 & 8));
	SetRenderState(device, D3DRS_ALPHATESTENABLE, ~(bits0 >> 11) & 1);
	SetRenderState(device, D3DRS_CULLMODE, s_cullTable[bits0 >> 14 & 3]);
	SetRenderState(device, D3DRS_FILLMODE, (~(bits0 >> 31) & 1) | 2);
	if (!(bits0 & 0x700))
	{
		SetRenderState(device, D3DRS_ALPHABLENDENABLE, 0);
	}
	else
	{
		SetRenderState(device, D3DRS_ALPHABLENDENABLE, 1);
		SetRenderState(device, D3DRS_BLENDOP, s_blendOpTable[bits0 >> 8 & 7]);
		SetRenderState(device, D3DRS_SRCBLEND, s_blendTable[bits0 & 0xF]);
		SetRenderState(device, D3DRS_DESTBLEND, s_blendTable[bits0 >> 4 & 0xF]);
		SetRenderState(device, D3DRS_BLENDOPALPHA, s_blendOpTable[bits0 >> 24 & 7]);
		SetRenderState(device, D3DRS_SRCBLENDALPHA, s_blendTable[bits0 >> 16 & 0xF]);
		SetRenderState(device, D3DRS_DESTBLENDALPHA, s_blendTable[bits0 >> 20 & 0xF]);
	}
	SetRenderState(device, D3DRS_SRGBWRITEENABLE, bits0 >> 30 & 1);

	unsigned int bits1 = stateBits[1];
	SetRenderState(device, D3DRS_ZWRITEENABLE, bits1 & 1);
	SetRenderState(device, D3DRS_ZENABLE, ~(bits1 >> 1) & 1);
	SetRenderState(device, D3DRS_ZFUNC, s_depthTestTable[bits1 >> 2 & 3]);
	R_ForceSetPolygonOffset(device, stateBits[1]);
	bits1 = stateBits[1];
	SetRenderState(device, D3DRS_STENCILENABLE, (bits1 & 0x40) != 0);
	if (!(bits1 & 0x80))
		bits1 = (bits1 & 0xFFFFF) | (bits1 & 0xFFF00) << 12;
	R_HW_SetFrontStencilOp(device, bits1 >> 8 & 7, bits1 >> 11 & 7, bits1 >> 14 & 7);
	R_HW_SetBackStencilOp(device, bits1 >> 20 & 7, bits1 >> 23 & 7, bits1 >> 26 & 7);
	SetRenderState(device, D3DRS_STENCILFUNC, s_stencilFuncTable[bits1 >> 17 & 7]);
	SetRenderState(device, D3DRS_CCW_STENCILFUNC, s_stencilFuncTable[bits1 >> 29]);
}
