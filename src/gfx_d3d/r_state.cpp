// gfx_d3d/r_state.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_state.h"

#include <math.h>
#include <string.h>
#include "gfx_d3d/r_init.h"
#include "qcommon/dvar.h"
#include "universal/com_math.h"
#include "universal/q_shared.h"

static inline void SetRenderState(IDirect3DDevice9 *device, unsigned int state, unsigned int value)
{
	device->lpVtbl->SetRenderState(device, state, value);
}

static inline unsigned int FloatBits(float value)
{
	unsigned int bits;
	__builtin_memcpy(&bits, &value, sizeof(bits));
	return bits;
}

static inline void SetSamplerState(IDirect3DDevice9 *device, unsigned int sampler, unsigned int type, unsigned int value)
{
	device->lpVtbl->SetSamplerState(device, sampler, type, value);
}

// Store 140200110  gfx_d3d/r_setstate_d3d.h:198
// Sets the sampler states whose fields differ between the two state words and returns the state the cache should
// now hold: an anisotropy of 0 or 1 isn't set, so the cache keeps the old one.
unsigned int R_HW_SetSamplerState(IDirect3DDevice9 *device, unsigned int sampler, unsigned int samplerState,
	unsigned int oldSamplerState)
{
	unsigned int diff = samplerState ^ oldSamplerState;
	if (diff & 0xF00)
		SetSamplerState(device, sampler, D3DSAMP_MINFILTER, samplerState >> 8 & 0xF);
	if (diff & 0xF000)
		SetSamplerState(device, sampler, D3DSAMP_MAGFILTER, samplerState >> 12 & 0xF);
	unsigned int result = samplerState;
	if (diff & 0xFF)
	{
		if ((samplerState & 0xFF) < 2)
			result = (oldSamplerState & 0xFF) | (samplerState & 0xFFFFFF00);
		else
			SetSamplerState(device, sampler, D3DSAMP_MAXANISOTROPY, samplerState & 0xFF);
	}
	if (diff & 0xF0000)
		SetSamplerState(device, sampler, D3DSAMP_MIPFILTER, samplerState >> 16 & 0xF);
	if (diff & 0x3F00000)
	{
		if (diff & 0x300000)
			SetSamplerState(device, sampler, D3DSAMP_ADDRESSU, samplerState >> 20 & 3);
		if (diff & 0xC00000)
			SetSamplerState(device, sampler, D3DSAMP_ADDRESSV, samplerState >> 22 & 3);
		if (diff & 0x3000000)
			SetSamplerState(device, sampler, D3DSAMP_ADDRESSW, samplerState >> 24 & 3);
	}
	if (diff >> 26 & 1)
		SetSamplerState(device, sampler, D3DSAMP_SRGBTEXTURE, samplerState >> 26 & 1);
	return result;
}

// Store 1402018B0  gfx_d3d/r_setstate_d3d.h:289
// Sets all of a sampler's states regardless of the cache, with the global mip bias; sRGB is left as it is.
void R_HW_ForceSamplerState(IDirect3DDevice9 *device, unsigned int sampler, unsigned int samplerState)
{
	SetSamplerState(device, sampler, D3DSAMP_MINFILTER, samplerState >> 8 & 0xF);
	SetSamplerState(device, sampler, D3DSAMP_MAGFILTER, samplerState >> 12 & 0xF);
	if ((samplerState & 0xFF) > 1)
		SetSamplerState(device, sampler, D3DSAMP_MAXANISOTROPY, samplerState & 0xFF);
	SetSamplerState(device, sampler, D3DSAMP_MIPFILTER, samplerState >> 16 & 0xF);
	SetSamplerState(device, sampler, D3DSAMP_MIPMAPLODBIAS, dx.mipBias);
	SetSamplerState(device, sampler, D3DSAMP_ADDRESSU, samplerState >> 20 & 3);
	SetSamplerState(device, sampler, D3DSAMP_ADDRESSV, samplerState >> 22 & 3);
	SetSamplerState(device, sampler, D3DSAMP_ADDRESSW, samplerState >> 24 & 3);
}

// Store 1401FFF40  gfx_d3d/r_setstate_d3d.h:500
// Sets the blend states whose fields changed (changedBits), enabling blending first if it was off.
void R_HW_SetBlend(IDirect3DDevice9 *device, bool blendWasEnabled, unsigned int changedBits, unsigned int stateBits0)
{
	if (!blendWasEnabled)
		SetRenderState(device, D3DRS_ALPHABLENDENABLE, 1);
	if (changedBits & 0x700)
		SetRenderState(device, D3DRS_BLENDOP, s_blendOpTable[stateBits0 >> 8 & 7]);
	if (changedBits & 0xF)
		SetRenderState(device, D3DRS_SRCBLEND, s_blendTable[stateBits0 & 0xF]);
	if (changedBits & 0xF0)
		SetRenderState(device, D3DRS_DESTBLEND, s_blendTable[stateBits0 >> 4 & 0xF]);
	if (changedBits & 0x7000000)
		SetRenderState(device, D3DRS_BLENDOPALPHA, s_blendOpTable[stateBits0 >> 24 & 7]);
	if (changedBits & 0xF0000)
		SetRenderState(device, D3DRS_SRCBLENDALPHA, s_blendTable[stateBits0 >> 16 & 0xF]);
	if (changedBits & 0xF00000)
		SetRenderState(device, D3DRS_DESTBLENDALPHA, s_blendTable[stateBits0 >> 20 & 0xF]);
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

// Store 1401FF6E0  gfx_d3d/r_state.cpp:2065
// The decal polygon offset of the state bits' class (1 or 2; 0 is none). The PC build has no shadow-map class: class
// 3 sets nothing. Without slope-scaled depth bias the bias is doubled instead.
void R_ForceSetPolygonOffset(IDirect3DDevice9 *device, unsigned int stateBits1)
{
	unsigned int offsetClass = stateBits1 & 0x30;
	if (offsetClass == 0x30)
		return;
	float scale = (float)(offsetClass >> 4);
	float bias = scale * r_polygonOffsetBias->current.value * r_polygonOffsetBiasMult->current.value * (1.0f / 65536.0f);
	scale = scale * r_polygonOffsetScale->current.value;
	if (g_slopeScaleDepthBias)
		SetRenderState(device, D3DRS_SLOPESCALEDEPTHBIAS, FloatBits(scale));
	else
		bias = bias + bias;
	SetRenderState(device, D3DRS_DEPTHBIAS, FloatBits(bias));
}

// Store 1401FE9A0  gfx_d3d/r_state.cpp:1055
// Brings the device's states from the first state word up to date, setting only what changed. Alpha testing keeps
// the previous alpha function; without blending, the blend fields stay as they were; a blend without separate alpha
// blends alpha the same way as colour.
void R_ChangeState_0(GfxCmdBufState *state, unsigned int stateBits0)
{
	unsigned int changed = stateBits0 ^ state->activeStateBits[0];
	if (!changed && !((stateBits0 ^ state->refStateBits[0]) & 0x7000700))
		return;
	IDirect3DDevice9 *device = state->prim.device;
	if (changed & 0x18000000)
		SetRenderState(device, D3DRS_COLORWRITEENABLE, ((stateBits0 & 0x8000000) ? 7u : 0u) | (stateBits0 >> 25 & 8));
	if (changed & 0x800)
		SetRenderState(state->prim.device, D3DRS_ALPHATESTENABLE, ~(stateBits0 >> 11) & 1);
	if (stateBits0 & 0x800)
	{
		stateBits0 |= state->activeStateBits[0] & 0x3000;
		changed &= ~0x3000u;
	}
	if (changed & 0x3000)
	{
		unsigned int func;
		unsigned char ref;
		if ((stateBits0 & 0x3000) == 0x1000)
		{
			ref = 0;
			func = 5;  // D3DCMP_GREATER
		}
		else
		{
			ref = 0x80;
			func = (stateBits0 & 0x3000) == 0x2000 ? 2u : 7u;  // D3DCMP_LESS, D3DCMP_GREATEREQUAL
		}
		IDirect3DDevice9 *alphaDevice = state->prim.device;
		SetRenderState(alphaDevice, D3DRS_ALPHAFUNC, func);
		if (state->alphaRef != ref)
		{
			SetRenderState(alphaDevice, D3DRS_ALPHAREF, ref);
			state->alphaRef = ref;
		}
	}
	if (changed & 0xC000)
		SetRenderState(device, D3DRS_CULLMODE, s_cullTable[stateBits0 >> 14 & 3]);
	if (changed & 0x80000000)
		SetRenderState(device, D3DRS_FILLMODE, (~(stateBits0 >> 31) & 1) | 2);
	if (changed & 0x40000000)
		SetRenderState(device, D3DRS_SRGBWRITEENABLE, stateBits0 >> 30 & 1);
	bool blendWasEnabled = (state->refStateBits[0] & 0x700) != 0;
	if (!(stateBits0 & 0x700))
	{
		stateBits0 ^= (stateBits0 ^ state->activeStateBits[0]) & 0x7FF07FF;
		if (blendWasEnabled)
			SetRenderState(device, D3DRS_ALPHABLENDENABLE, 0);
	}
	else
	{
		if (!(stateBits0 & 0x7000000))
		{
			stateBits0 = (stateBits0 & 0xF800FFFF) | (stateBits0 & 0x7FF) << 16;
			changed ^= (changed ^ stateBits0 ^ state->activeStateBits[0]) & 0x7FF0000;
		}
		R_HW_SetBlend(device, blendWasEnabled, changed, stateBits0);
	}
	state->activeStateBits[0] = stateBits0;
}

// Store 1401FEBE0  gfx_d3d/r_state.cpp:1195
// The same for the second state word: depth, polygon offset and stencil. A depth test that's off keeps the previous
// depth function, stencil off keeps the previous stencil fields, and a one-sided stencil gives the back face the
// front face's.
void R_ChangeState_1(GfxCmdBufState *state, unsigned int stateBits1)
{
	unsigned int changed = stateBits1 ^ state->activeStateBits[1];
	if (!changed)
		return;
	IDirect3DDevice9 *device = state->prim.device;
	if (changed & 1)
		SetRenderState(device, D3DRS_ZWRITEENABLE, stateBits1 & 1);
	if (changed & 2)
		SetRenderState(device, D3DRS_ZENABLE, ~(stateBits1 >> 1) & 1);
	if (stateBits1 & 2)
	{
		stateBits1 |= state->activeStateBits[1] & 0xC;
		changed &= ~0xCu;
	}
	if (changed & 0xC)
		SetRenderState(device, D3DRS_ZFUNC, s_depthTestTable[stateBits1 >> 2 & 3]);
	if (changed & 0x30)
		R_ForceSetPolygonOffset(device, stateBits1);
	if (!(stateBits1 & 0x40))
	{
		if (changed & 0x40)
			SetRenderState(device, D3DRS_STENCILENABLE, 0);
		changed = 0;
		stateBits1 = ((stateBits1 ^ state->activeStateBits[1]) & 0x7F) ^ state->activeStateBits[1];
	}
	else if (changed & 0x40)
	{
		SetRenderState(device, D3DRS_STENCILENABLE, 1);
	}
	if (!(stateBits1 & 0x80))
	{
		stateBits1 = (stateBits1 & 0xFFFFF) | (stateBits1 & 0xFFF00) << 12;
		changed = stateBits1 ^ state->activeStateBits[1];
	}
	if (changed & 0x1FF00)
		R_HW_SetFrontStencilOp(device, stateBits1 >> 8 & 7, stateBits1 >> 11 & 7, stateBits1 >> 14 & 7);
	if (changed & 0x1FF00000)
		R_HW_SetBackStencilOp(device, stateBits1 >> 20 & 7, stateBits1 >> 23 & 7, stateBits1 >> 26 & 7);
	if (changed & 0xE0000)
		SetRenderState(device, D3DRS_STENCILFUNC, s_stencilFuncTable[stateBits1 >> 17 & 7]);
	if (changed & 0xE0000000)
		SetRenderState(device, D3DRS_CCW_STENCILFUNC, s_stencilFuncTable[stateBits1 >> 29]);
	state->activeStateBits[1] = stateBits1;
}

// Store 140200AC0  gfx_d3d/r_state.cpp:1341
// Binds an image to a sampler (the high bit of samplerIndex picks a vertex sampler, D3DVERTEXTEXTURESAMPLER0 + n) and
// sets its sampler states when the state byte or the image's sRGB reads changed and the decoded state differs.
void R_SetSampler(GfxCmdBufContext context, unsigned int samplerIndex, unsigned char samplerState,
	const GfxImage *image)
{
	GfxCmdBufState *state = context.state;
	unsigned int index = samplerIndex & 0x7FFFFFFF;
	bool vertexSampler = samplerIndex >> 31;
	unsigned int arrayIndex = vertexSampler ? index + 0x10 : index;
	if (state->samplerImage[arrayIndex] != image)
	{
		state->samplerImage[arrayIndex] = image;
		IDirect3DDevice9 *device = state->prim.device;
		device->lpVtbl->SetTexture(device, vertexSampler ? index + 0x101 : index, image->texture);
	}
	unsigned int srgb = (image->flags & 1) << 26;
	if (state->samplerState[arrayIndex] == samplerState
		&& (state->decodedSamplerState[arrayIndex] & 0x4000000) == srgb)
		return;
	state->samplerState[arrayIndex] = samplerState;
	unsigned int decoded = ((((samplerState & 0x80) | 0x54) * 2 | (samplerState & 0x40)) * 2 | (samplerState & 0x20)) << 16
		| s_decodeSamplerFilterState[samplerState & 0x1F] | srgb;
	unsigned int old = state->decodedSamplerState[arrayIndex];
	if (old != decoded)
		state->decodedSamplerState[arrayIndex] = R_HW_SetSamplerState(state->prim.device,
			vertexSampler ? index + 0x101 : index, decoded, old);
}

// Store 140200BD0  gfx_d3d/r_state.cpp:1507
// A sampler's states without an image: forgets the bound image and sets the states when the state byte changed and
// the decoded state differs (no sRGB reads).
void R_SetSamplerState(GfxCmdBufState *state, unsigned int samplerIndex, unsigned char samplerState)
{
	unsigned int index = samplerIndex & 0x7FFFFFFF;
	bool vertexSampler = samplerIndex >> 31;
	unsigned int arrayIndex = vertexSampler ? index + 0x10 : index;
	state->samplerImage[arrayIndex] = nullptr;
	if (state->samplerState[arrayIndex] == samplerState)
		return;
	state->samplerState[arrayIndex] = samplerState;
	unsigned int decoded = ((((samplerState & 0x80) | 0x54) * 2 | (samplerState & 0x40)) * 2 | (samplerState & 0x20)) << 16
		| s_decodeSamplerFilterState[samplerState & 0x1F];
	unsigned int old = state->decodedSamplerState[arrayIndex];
	if (old != decoded)
		state->decodedSamplerState[arrayIndex] = R_HW_SetSamplerState(state->prim.device,
			vertexSampler ? index + 0x101 : index, decoded, old);
}

// Store 1401FE7D0  gfx_d3d/r_state.cpp:830
// The PC's depth ranges are viewport depth ranges: the scene draws in [1/64, 1], the view model in front of it in
// [0, 1/64]. Sets the viewport with the new range and puts the scissor rectangle back.
void R_ChangeDepthRange(GfxCmdBufState *state, int depthRangeType)
{
	state->depthRangeType = depthRangeType;
	float depthNear, depthFar;
	if (depthRangeType == 0)
	{
		depthNear = 0.015625f;
		depthFar = 1.0f;
	}
	else
	{
		depthFar = 0.015625f;
		depthNear = 0.0f;
	}
	IDirect3DDevice9 *device = state->prim.device;
	state->depthRangeNear = depthNear;
	state->depthRangeFar = depthFar;
	D3DVIEWPORT9 viewport;
	viewport.X = state->viewport.x;
	viewport.Y = state->viewport.y;
	viewport.Width = state->viewport.width;
	viewport.Height = state->viewport.height;
	viewport.MinZ = depthNear;
	viewport.MaxZ = depthFar;
	device->lpVtbl->SetViewport(device, &viewport);
	RECT rect;
	rect.left = state->scissorX;
	rect.top = state->scissorY;
	rect.right = state->scissorX + state->scissorW;
	rect.bottom = state->scissorY + state->scissorH;
	device->lpVtbl->SetScissorRect(device, &rect);
}

// Store 1401FEDF0  gfx_d3d/r_state.cpp:866
void R_ClearAllStreamSources(GfxCmdBufPrimState *state)
{
	if (state->streams[0].vb || state->streams[0].offset || state->streams[0].stride)
		R_ChangeStreamSource(state, 0, nullptr, 0, 0);
	if (state->streams[1].vb || state->streams[1].offset || state->streams[1].stride)
		R_ChangeStreamSource(state, 1, nullptr, 0, 0);
}

// Store 1401FF230  gfx_d3d/r_state.cpp:1801
// Samplers 16-19 are the vertex samplers (D3DVERTEXTEXTURESAMPLER0 + n).
void R_DisableSampler(GfxCmdBufState *state, unsigned int samplerIndex)
{
	IDirect3DDevice9 *device = state->prim.device;
	device->lpVtbl->SetTexture(device, samplerIndex < 16 ? samplerIndex : samplerIndex + 0xF1, nullptr);
	state->samplerImage[samplerIndex] = nullptr;
}

// Store 1401FF320  gfx_d3d/r_state.cpp:875
void R_DrawIndexedPrimitive(GfxCmdBufPrimState *state, const GfxDrawPrimArgs *args)
{
	state->device->lpVtbl->DrawIndexedPrimitive(state->device, 4, 0, 0, args->vertexCount, args->baseIndex,
		args->triCount);  // D3DPT_TRIANGLELIST
}

// Store 1402002A0  gfx_d3d/r_state.cpp:2390
void R_HW_SetScissor(GfxCmdBufState *state, const GfxViewport *scissor)
{
	RECT rect;
	rect.left = scissor->x;
	rect.top = scissor->y;
	rect.right = scissor->x + scissor->width;
	rect.bottom = scissor->height + scissor->y;
	state->prim.device->lpVtbl->SetScissorRect(state->prim.device, &rect);
	state->scissorX = scissor->x;
	state->scissorY = scissor->y;
	state->scissorW = scissor->width;
	state->scissorH = scissor->height;
}

// Store 1401FFDD0  gfx_d3d/r_state.cpp:2441
void R_HW_DisableScissor(GfxCmdBufState *state)
{
	SetRenderState(state->prim.device, D3DRS_SCISSORTESTENABLE, 0);
	state->scissorW = 0x1000;
	state->scissorX = 0;
	state->scissorY = 0;
	state->scissorH = 0x1000;
}

// Store 1401FFE20  gfx_d3d/r_state.cpp:2462
void R_HW_EnableScissor2D(GfxCmdBufState *state, const GfxViewport *scissor)
{
	SetRenderState(state->prim.device, D3DRS_SCISSORTESTENABLE, 1);
	R_HW_SetScissor(state, scissor);
}

// Store 1401FFE60  gfx_d3d/r_state.cpp:2416
// sub_1401FF360 does what the reference does inline here: R_Set3D and the viewport update.
void R_HW_EnableScissor(GfxCmdBufContext context, const GfxViewport *scissor)
{
	GfxCmdBufState *state = context.state;
	sub_1401FF360(context);
	SetRenderState(state->prim.device, D3DRS_SCISSORTESTENABLE, 1);
	R_HW_SetScissor(state, scissor);
}

// Store 140200660  gfx_d3d/r_state.cpp (PC only)
// The render states the PC renderer keeps on for good: separate alpha blending and two-sided stencil, and the depth
// test off until a material turns it on.
void sub_140200660(IDirect3DDevice9 *device)
{
	SetRenderState(device, D3DRS_SEPARATEALPHABLENDENABLE, 1);
	SetRenderState(device, D3DRS_TWOSIDEDSTENCILMODE, 1);
	SetRenderState(device, D3DRS_ZENABLE, 0);
}

// Store 1401FFCE0  gfx_d3d/r_state.cpp:715
const GfxImage *R_GetTextureFromCode(GfxCmdBufSourceState *source, unsigned int codeTexture, unsigned char *samplerState)
{
	*samplerState = source->codeImageSamplerStates[codeTexture];
	return source->codeImages[codeTexture];
}

// Store 140201260  gfx_d3d/r_state.cpp:735
void R_TextureFromCodeError(GfxCmdBufSourceState *source, unsigned int codeTexture)
{
	(void)source;
	Com_Error(ERR_DROP, "Tried to use '%s' when it isn't valid\n", data_144432508[codeTexture]);
}

// Sets the device viewport with the state's depth range, then puts the scissor rectangle back (both PC viewport
// changes do this).
static inline void R_HW_SetViewportAndScissor(GfxCmdBufState *state, IDirect3DDevice9 *device, int x, int y, int width,
	int height)
{
	int scissorX = state->scissorX, scissorY = state->scissorY, scissorW = state->scissorW, scissorH = state->scissorH;
	D3DVIEWPORT9 viewport;
	viewport.X = x;
	viewport.Y = y;
	viewport.Width = width;
	viewport.Height = height;
	viewport.MinZ = state->depthRangeNear;
	viewport.MaxZ = state->depthRangeFar;
	device->lpVtbl->SetViewport(device, &viewport);
	RECT rect;
	rect.left = scissorX;
	rect.top = scissorY;
	rect.right = scissorX + scissorW;
	rect.bottom = scissorY + scissorH;
	device->lpVtbl->SetScissorRect(device, &rect);
}

// Store 1402010F0  gfx_d3d/r_state.cpp:1684
void R_SetViewport(GfxCmdBufState *state, const GfxViewport *viewport)
{
	if (viewport->x == state->viewport.x && viewport->y == state->viewport.y && viewport->width == state->viewport.width
		&& viewport->height == state->viewport.height)
		return;
	state->viewport = *viewport;
	R_HW_SetViewportAndScissor(state, state->prim.device, viewport->x, viewport->y, viewport->width, viewport->height);
}

// R_GetViewport (r_state.cpp): the full render target or the scene viewport, shrunk about its centre by
// r_scaleViewport outside 2D.
static inline void R_GetViewportInline(const GfxCmdBufSourceState *source, GfxViewport *viewport)
{
	if (source->viewportBehavior == 1)
	{
		viewport->x = 0;
		viewport->y = 0;
		viewport->width = source->renderTargetWidth;
		viewport->height = source->renderTargetHeight;
	}
	else
	{
		*viewport = source->sceneViewport;
	}
	float scale = data_14418F160;
	if (source->viewMode != 2 && scale != 1.0f)
	{
		float border = 1.0f - scale;
		float width = (float)viewport->width;
		int scaledWidth = (int)(width * scale);
		viewport->x += (int)(border * width * 0.5f);
		viewport->y += (int)(border * (float)viewport->height * 0.5f);
		viewport->width = scaledWidth > 1 ? scaledWidth : 1;
		int scaledHeight = (int)((float)viewport->height * scale);
		viewport->height = scaledHeight > 1 ? scaledHeight : 1;
	}
}

// R_UpdateViewport (r_state.cpp): the viewport is clean, and the shader constants that depend on it current: the
// render target size and its reciprocal, and the viewport's scale and offset in texture space.
static inline void R_UpdateViewportInline(GfxCmdBufSourceState *source, const GfxViewport *viewport)
{
	source->viewportIsDirty = false;
	float targetHeight = (float)source->renderTargetHeight;
	float targetWidth = (float)source->renderTargetWidth;
	source->consts[0x1B][0] = targetWidth;  // CONST_SRC_CODE_RENDER_TARGET_SIZE
	source->consts[0x1B][1] = targetHeight;
	float invWidth = 1.0f / targetWidth;
	float invHeight = 1.0f / targetHeight;
	source->consts[0x1B][2] = invWidth;
	source->consts[0x1B][3] = invHeight;
	++source->constVersions[0x1B];
	source->consts[0x47][2] = 0.0f;
	source->consts[0x47][3] = 1.0f;
	float halfHeight = (float)viewport->height * invHeight * 0.5f;
	float halfWidth = (float)viewport->width * invWidth * 0.5f;
	source->consts[0x47][1] = -halfHeight;
	source->consts[0x47][0] = halfWidth;
	++source->constVersions[0x47];
	source->consts[0x48][2] = 0.0f;
	source->consts[0x48][3] = 0.0f;
	source->consts[0x48][0] = (float)viewport->x * invWidth + halfWidth + invWidth * 0.5f;
	source->consts[0x48][1] = (float)viewport->y * invHeight + halfHeight + invHeight * 0.5f;
	++source->constVersions[0x48];
}

// Store 1401FFD00  gfx_d3d/r_state.cpp
void R_GetViewport(const GfxCmdBufSourceState *source, GfxViewport *viewport)
{
	R_GetViewportInline(source, viewport);
}

// Store 140201280  gfx_d3d/r_state.cpp
void R_UpdateViewport(GfxCmdBufSourceState *source, const GfxViewport *viewport)
{
	R_UpdateViewportInline(source, viewport);
}

// Store 1401FF360  gfx_d3d/r_state.cpp (R_HW_EnableScissor's R_Set3D and viewport update, r_state.cpp:2416, as a
// function of its own; R_GetViewport, R_SetViewport and R_UpdateViewport inlined)
void sub_1401FF360(GfxCmdBufContext context)
{
	GfxCmdBufSourceState *source = context.source;
	R_Set3D(source);
	if (!source->viewportIsDirty)
		return;
	GfxViewport viewport;
	R_GetViewportInline(source, &viewport);
	GfxCmdBufState *state = context.state;
	if (viewport.x != state->viewport.x || viewport.y != state->viewport.y || viewport.width != state->viewport.width
		|| viewport.height != state->viewport.height)
	{
		state->viewport = viewport;
		R_HW_SetViewportAndScissor(state, state->prim.device, viewport.x, viewport.y, viewport.width, viewport.height);
	}
	R_UpdateViewportInline(source, &viewport);
}

// Store 1401BA5A0  gfx_d3d/r_state.h:808
void R_SetStreamSource(GfxCmdBufPrimState *state, IDirect3DVertexBuffer9 *vb, unsigned int offset, unsigned int stride)
{
	R_SetDoubleStreamSource(state, vb, offset, stride, nullptr, 0, 0);
}

// Store 140200760  gfx_d3d (R_DrawQuadMesh's streams, r_meshdata.cpp:138)
// A dynamic mesh's vertices on stream 0 from its start, nothing on stream 1.
void sub_140200760(GfxCmdBufState *state, const GfxMeshData *mesh)
{
	R_SetStreamSourceInline(&state->prim, mesh->vbBuffer, 0, mesh->vertSize);
}

// Store 1402008D0  gfx_d3d/r_state.cpp:1875
// Switches render targets: sRGB writes off, the target's image unbound from every sampler (R_UnbindImage), the colour
// surface (with a full viewport and the depth range reset) and the depth-stencil surface each set when they change,
// and the view left for the next draw to set up.
void R_SetRenderTarget(GfxCmdBufContext context, int newTargetId)
{
	GfxCmdBufState *state = context.state;
	if (newTargetId == state->renderTargetId)
		return;
	if (state->activeStateBits[0] >> 30 & 1)
	{
		state->refStateBits[0] &= 0xBFFFFFFF;
		state->activeStateBits[0] &= 0xBFFFFFFF;
		SetRenderState(state->prim.device, D3DRS_SRGBWRITEENABLE, 0);
	}
	const GfxImage *image = gfxRenderTargets[newTargetId].image;
	if (image)
	{
		for (unsigned int samplerIndex = 0; samplerIndex < 20; ++samplerIndex)
		{
			if (state->samplerImage[samplerIndex] == image)
			{
				state->prim.device->lpVtbl->SetTexture(state->prim.device,
					samplerIndex < 16 ? samplerIndex : samplerIndex + 0xF1, nullptr);
				state->samplerImage[samplerIndex] = nullptr;
			}
		}
	}
	int oldTargetId = state->renderTargetId;
	IDirect3DDevice9 *device = state->prim.device;
	const GfxRenderTarget *target = &gfxRenderTargets[newTargetId];
	bool setDepth = false;
	if (oldTargetId == 16 || gfxRenderTargets[oldTargetId].color != target->color)
	{
		device->lpVtbl->SetRenderTarget(device, 0, target->color);
		oldTargetId = state->renderTargetId;
		state->viewport.x = 0;
		state->viewport.y = 0;
		state->viewport.width = target->width;
		state->viewport.height = target->height;
		state->depthRangeType = -1;
		state->depthRangeNear = 0.0f;
		state->depthRangeFar = 1.0f;
		if (oldTargetId == 16)
			setDepth = true;
	}
	if (!setDepth && gfxRenderTargets[oldTargetId].depthStencil != target->depthStencil)
		setDepth = true;
	if (setDepth)
		device->lpVtbl->SetDepthStencilSurface(device, target->depthStencil);
	state->renderTargetId = newTargetId;
	context.source->viewMode = 0;
	context.source->viewportIsDirty = true;
}

// Store 140201DD0  gfx_d3d/r_state_utils.cpp:102
// Resets the command buffer state to what it makes the device hold: the default state bits (depth test, write and
// colour writes on, as R_SetupPass would set them) applied in full, alpha ref 0, every sampler forced to state 1 with
// no image, no render target, a full depth range and scissor, and shaders and vertex declaration unknown.
void R_InitCmdBufState(GfxCmdBufState *state)
{
	IDirect3DDevice9 *device = state->prim.device;
	memset(state, 0, sizeof(*state));
	state->prim.device = device;
	state->activeStateBits[0] = 0x18004800;
	state->activeStateBits[1] = 2;
	state->depthRangeType = -1;
	state->depthRangeNear = 0.0f;
	state->depthRangeFar = 1.0f;
	state->renderTargetId = 16;
	state->refStateBits[0] = 0x18004800;
	state->refStateBits[1] = 2;
	sub_140200340(device, state->activeStateBits);
	SetRenderState(state->prim.device, D3DRS_ALPHAREF, 0);
	state->alphaRef = 0;
	unsigned int decoded = s_decodeSamplerFilterState[1] | 0x1500000;  // the decoded state of sampler state 1
	for (unsigned int samplerIndex = 16; samplerIndex - 16 < data_14443269C; ++samplerIndex)
	{
		R_HW_ForceSamplerState(state->prim.device, samplerIndex + 0xF1, decoded);
		state->samplerState[samplerIndex] = 1;
		state->decodedSamplerState[samplerIndex] = decoded;
	}
	for (unsigned int samplerIndex = 0; samplerIndex < data_144432698; ++samplerIndex)
	{
		R_HW_ForceSamplerState(state->prim.device, samplerIndex, decoded);
		state->samplerState[samplerIndex] = 1;
		state->decodedSamplerState[samplerIndex] = decoded;
	}
	state->pixelShader = (const MaterialPixelShader *)0xFFFFFFFFull;
	state->prim.vertexDecl = (IDirect3DVertexDeclaration9 *)~0ull;
	state->scissorW = 0x1000;
	state->scissorH = 0x1000;
}

// Store 1401B8160, 1401B8190, 1401B81C0  gfx_d3d (PC only)
// Unbind the pixel shader, the vertex declaration or the vertex shader from the device, if there is one, and forget
// it in gfxCmdBufState (so a shader or declaration about to be released isn't left bound).
void sub_1401B8160()
{
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	if (device)
		device->lpVtbl->SetPixelShader(device, nullptr);
	gfxCmdBufState.pixelShader = nullptr;
}

void sub_1401B8190()
{
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	if (device)
		device->lpVtbl->SetVertexDeclaration(device, nullptr);
	gfxCmdBufState.prim.vertexDecl = nullptr;
}

void sub_1401B81C0()
{
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	if (device)
		device->lpVtbl->SetVertexShader(device, nullptr);
	gfxCmdBufState.vertexShader = nullptr;
}


// Store 1401C2B50  gfx_d3d/r_buffers.cpp (IW4 PC's R_LockIndexBuffer; the linker folded R_LockVertexBuffer into it)
// A lock that fails is fatal.
void *R_LockIndexBuffer(void *buffer, int offset, int bytes, int lockFlags)
{
	void *data;
	long hr = (*(IDirect3DBufferVtbl **)buffer)->Lock(buffer, offset, bytes, &data, lockFlags);
	if (hr < 0)
		Sys_DirectXFatalError(hr);
	return data;
}

// Store 1401C2A40  gfx_d3d/r_buffers.cpp (IW4 PC's R_UnlockIndexBuffer, R_UnlockVertexBuffer folded in)
void R_UnlockIndexBuffer(void *buffer)
{
	(*(IDirect3DBufferVtbl **)buffer)->Unlock(buffer);
}

// Store 1401FBBE0  gfx_d3d/r_state.cpp (PC: R_SetIndexData)
// Appends a draw's indices to the dynamic index buffer (from the start of the pool when they don't fit: discarding
// it, otherwise without overwriting what the GPU may still read), sets it as the index buffer, and returns the first
// index.
int R_SetIndexData(GfxCmdBufPrimState *state, const unsigned short *indices, int triCount)
{
	if (data_14419D150->used + triCount * 3 > data_14419D150->total)
		data_14419D150->used = 0;
	if (!data_14419D150->used)
		data_14419D150 = &data_14419D138;
	GfxDynamicBuffer *ib = data_14419D150;
	int baseIndex = ib->used;
	void *buffer = ib->buffer;
	void *data = R_LockIndexBuffer(buffer, ib->used * 2, triCount * 6, ib->used ? 0x1000 : 0x2000);  // NOOVERWRITE : DISCARD
	memcpy(data, indices, triCount * 6);
	R_UnlockIndexBuffer(buffer);
	if (state->indexBuffer != buffer)
	{
		state->indexBuffer = (IDirect3DIndexBuffer9 *)buffer;
		state->device->lpVtbl->SetIndices(state->device, (IDirect3DIndexBuffer9 *)buffer);
	}
	data_14419D150->used += triCount * 3;
	return baseIndex;
}

// Store 1401FBCE0  gfx_d3d/r_state.cpp (PC only)
// Whether this many triangles' indices don't fit in what is left of the dynamic index buffer (R_SetIndexData would
// start it over, so a batch gathered in it must be drawn first).
bool sub_1401FBCE0(int triCount)
{
	return data_14419D150->used + triCount * 3 > data_14419D150->total;
}

// Store 1401FE780  gfx_d3d/r_state.cpp:324
// Changes the depth hack (the view model's near clip plane): every matrix made with the projection is out of date,
// and code constant 0x51's w changes sign.
void R_ChangeDepthHackNearClip(GfxCmdBufSourceState *source, unsigned int depthHackFlags)
{
	if (depthHackFlags == source->depthHackFlags)
		return;
	++source->matrixVersions[1];
	++source->matrixVersions[2];
	++source->matrixVersions[7];
	++source->matrixVersions[10];
	++source->matrixVersions[13];
	source->consts[0x51][3] = -source->consts[0x51][3];
	++source->constVersions[0x51];
	source->depthHackFlags = depthHackFlags;
}

// Store 1401FE8D0  gfx_d3d/r_state.cpp:383
void R_ChangeObjectPlacementAlternate(GfxCmdBufSourceState *source, const GfxScaledPlacement *placement,
	int worldMatrixAlternateIndex)
{
	R_ChangeObjectPlacement_Core(source, &placement->base, placement->scale, worldMatrixAlternateIndex);
}

// Store 1401FE990  gfx_d3d/r_state.cpp:361
void R_ChangeObjectScaledPlacementRemote(GfxCmdBufSourceState *source, const GfxScaledPlacement *placement)
{
	R_ChangeObjectPlacement_Core(source, &placement->base, placement->scale, 0);
}

// Store 1401FC640  gfx_d3d/r_state.cpp (PC: R_SetVertexData)
// Appends vertices to the dynamic vertex buffer (the caller has made room) and returns their byte offset.
int R_SetVertexData(GfxCmdBufState *state, const void *data, int vertexCount, int stride)
{
	(void)state;
	int bytes = vertexCount * stride;
	GfxDynamicBuffer *vb = data_14419D1A8;
	int offset = vb->used;
	void *buffer = vb->buffer;
	void *dest = R_LockIndexBuffer(buffer, vb->used, bytes, vb->used ? 0x1000 : 0x2000);
	Com_Memcpy(dest, data, bytes);
	R_UnlockIndexBuffer(buffer);
	data_14419D1A8->used = offset + bytes;
	return offset;
}

// Store 1401DB2C0  gfx_d3d/r_image.cpp (PC: Image_GetSurface)
// The image's top mip surface (with a reference the caller releases).
IDirect3DSurface9 *Image_GetSurface(const GfxImage *image)
{
	IDirect3DSurface9 *surface;
	(*(IDirect3DTexture9Vtbl **)image->texture)->GetSurfaceLevel(image->texture, 0, &surface);
	return surface;
}

// Store 1401B0120  gfx_d3d (PC)
// Copies the current render target into an image (linear filtering, whole surfaces).
void sub_1401B0120(GfxCmdBufContext context, const GfxImage *image)
{
	IDirect3DSurface9 *surface = Image_GetSurface(image);
	IDirect3DDevice9 *device = context.state->prim.device;
	device->lpVtbl->StretchRect(device, gfxRenderTargets[context.state->renderTargetId].color, nullptr, surface, nullptr,
		2);  // D3DTEXF_LINEAR
	(*(IUnknownVtbl **)surface)->Release(surface);
}

// Store 1401B7110  gfx_d3d (PC)
// Creates the occlusion queries (16 pairs; one that can't be made is null), none issued.
void sub_1401B7110()
{
	Sys_EnterCriticalSection(0x26);
	for (OcclusionQuery *pair = occlusionQueryArray; pair != occlusionQueryArray + 16; ++pair)
	{
		for (int i = 0; i < 2; ++i)
		{
			IDirect3DQuery9 *query;
			IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
			if (device->lpVtbl->CreateQuery(device, 9, &query) < 0)  // D3DQUERYTYPE_OCCLUSION
				query = nullptr;
			pair->query[i] = query;
			pair->issued[i] = false;
		}
	}
	Sys_LeaveCriticalSection(0x26);
}

// Every matrix made from the world matrix has to be derived again; the world matrix itself is what the caller sets.
static inline void R_WorldMatrixChanged(GfxCmdBufSourceState *source)
{
	++source->matrixVersions[5];
	source->constVersions[0x54 + 20] = source->matrixVersions[5];
	++source->matrixVersions[6];
	++source->matrixVersions[7];
	++source->matrixVersions[4];
}

// Store 140202190  gfx_d3d/r_state_utils.cpp:299
// Back to 3D drawing: the 3D view, and a world matrix that only takes the eye offset away (R_CmdBufSet3D inlined).
void R_Set3D(GfxCmdBufSourceState *source)
{
	if (source->viewMode == 1)
		return;
	source->viewMode = 1;  // VIEW_MODE_3D
	source->viewParms = *source->viewParms3D;
	source->eyeOffset[0] = source->viewParms.camera.origin[0];
	source->eyeOffset[1] = source->viewParms.camera.origin[1];
	source->eyeOffset[2] = source->viewParms.camera.origin[2];
	source->eyeOffset[3] = 1.0f;
	++source->matrixVersions[0];
	++source->matrixVersions[1];
	++source->matrixVersions[2];
	R_WorldMatrixChanged(source);
	float(*world)[4] = source->matrices[20];
	for (int row = 0; row < 4; ++row)
	{
		for (int column = 0; column < 4; ++column)
			world[row][column] = row == column ? 1.0f : 0.0f;
	}
	world[3][0] -= source->eyeOffset[0];
	world[3][1] -= source->eyeOffset[1];
	world[3][2] -= source->eyeOffset[2];
}

// Store 140201840  gfx_d3d/r_state_utils.cpp
// The world matrix, to be written by the caller.
float (*R_GetActiveWorldMatrix(GfxCmdBufSourceState *source))[4]
{
	R_WorldMatrixChanged(source);
	return source->matrices[20];
}

static inline void R_CopyMatrix(const float from[4][4], float to[4][4])
{
	__builtin_memcpy(to, from, 0x40);
}

// Store 1401FF010  gfx_d3d/r_state.cpp (R_DeriveCodeMatrix's projection case, as a function of its own)
void sub_1401FF010(GfxCmdBufSourceState *source)
{
	R_CopyMatrix(source->viewParms.projectionMatrix, source->matrices[4]);
	if (source->depthHackFlags == 2)
		source->matrices[4][3][2] = source->viewParms.camera.depthHackNearClip;
	source->constVersions[0x54 + 4] = source->matrixVersions[1];
}

// Store 1401FF070  gfx_d3d/r_state.cpp:466
void R_DeriveViewProjectionMatrix(GfxCmdBufSourceState *source)
{
	if (source->depthHackFlags == 2)
	{
		if (source->constVersions[0x54 + 4] != source->matrixVersions[1])
			sub_1401FF010(source);
		MatrixMultiply44(source->viewParms.viewMatrix, source->matrices[4], source->matrices[8]);
	}
	else
	{
		R_CopyMatrix(source->viewParms.viewProjectionMatrix, source->matrices[8]);
	}
	source->constVersions[0x54 + 8] = source->matrixVersions[2];
}

// Store 1401FF110  gfx_d3d/r_state.cpp:424
void R_DeriveWorldViewMatrix(GfxCmdBufSourceState *source, unsigned int worldMatrixIndex)
{
	unsigned int world = 20 + 12 * worldMatrixIndex;
	MatrixMultiply44(source->matrices[world], source->viewParms.viewMatrix, source->matrices[world + 4]);
	source->constVersions[0x54 + world + 4] = source->matrixVersions[(world + 4) >> 2];
}

// Store 1401FF180  gfx_d3d/r_state.cpp:494
void R_DeriveWorldViewProjectionMatrix(GfxCmdBufSourceState *source, unsigned int worldMatrixIndex)
{
	unsigned int world = 20 + 12 * worldMatrixIndex;
	const float(*viewProjection)[4] = source->viewParms.viewProjectionMatrix;
	if (source->depthHackFlags == 2)
	{
		if (source->constVersions[0x54 + 8] != source->matrixVersions[2])
			R_DeriveViewProjectionMatrix(source);
		viewProjection = source->matrices[8];
	}
	MatrixMultiply44(source->matrices[world], viewProjection, source->matrices[world + 8]);
	source->constVersions[0x54 + world + 8] = source->matrixVersions[(world + 8) >> 2];
}

// Store 1401FF790  gfx_d3d/r_state.cpp:552
// World space to the outdoor lookup texture, for a point moved 32 units towards the eye.
void R_GenerateWorldOutdoorLookupMatrix(GfxCmdBufSourceState *source, float outMatrix[4][4])
{
	const float(*inverseView)[4] = (const float(*)[4])R_GetCodeMatrix(source, 0x55, 0);
	float viewOffset[4] = { 0.0f, 0.0f, -32.0f, 0.0f };
	float worldOffset[4];
	MatrixTransformVector44(viewOffset, inverseView, worldOffset);
	worldOffset[2] += 0.0f;
	float lookupOffset[4];
	MatrixTransformVector44(worldOffset, data_14418F100, lookupOffset);
	float world[4][4];
	R_CopyMatrix(source->matrices[20], world);
	world[3][0] += source->eyeOffset[0];
	world[3][1] += source->eyeOffset[1];
	world[3][2] += source->eyeOffset[2];
	MatrixMultiply44(world, data_14418F100, outMatrix);
	outMatrix[3][0] += lookupOffset[0];
	outMatrix[3][1] += lookupOffset[1];
	outMatrix[3][2] += lookupOffset[2];
	outMatrix[3][3] += lookupOffset[3];
	source->constVersions[0x54 + 16] = source->matrixVersions[4];
}

// The shadow lookup matrix, moved from the origin it was made for to the eye (R_DeriveShadowLookupMatrix,
// r_state.cpp:528; the reference's is relative to the world's origin).
static inline void R_DeriveShadowLookupMatrix(GfxCmdBufSourceState *source)
{
	float(*lookup)[4] = source->matrices[12];
	R_CopyMatrix(source->shadowLookupMatrix, lookup);
	float x = source->eyeOffset[0] - source->shadowLookupOrigin[0];
	float y = source->eyeOffset[1] - source->shadowLookupOrigin[1];
	float z = source->eyeOffset[2] - source->shadowLookupOrigin[2];
	for (int column = 0; column < 4; ++column)
		lookup[3][column] = x * lookup[0][column] + y * lookup[1][column] + z * lookup[2][column] + lookup[3][column];
	source->constVersions[0x54 + 12] = source->matrixVersions[3];
}

// R_DeriveCodeMatrix (r_state.cpp:604): a matrix's first form from the view, the world matrices and the lookups. The
// world matrices themselves (20, 32, 44) aren't derived: whoever sets them makes them current.
static inline void R_DeriveCodeMatrix(GfxCmdBufSourceState *source, unsigned int baseIndex)
{
	switch (baseIndex)
	{
	case 0:
		R_CopyMatrix(source->viewParms.viewMatrix, source->matrices[0]);
		source->constVersions[0x54] = source->matrixVersions[0];
		break;
	case 4:
		sub_1401FF010(source);
		break;
	case 8:
		R_DeriveViewProjectionMatrix(source);
		break;
	case 12:
		R_DeriveShadowLookupMatrix(source);
		break;
	case 16:
		R_GenerateWorldOutdoorLookupMatrix(source, source->matrices[16]);
		break;
	case 24:
		R_DeriveWorldViewMatrix(source, 0);
		break;
	case 28:
		R_DeriveWorldViewProjectionMatrix(source, 0);
		break;
	case 36:
		R_DeriveWorldViewMatrix(source, 1);
		break;
	case 40:
		R_DeriveWorldViewProjectionMatrix(source, 1);
		break;
	case 48:
		R_DeriveWorldViewMatrix(source, 2);
		break;
	case 52:
		R_DeriveWorldViewProjectionMatrix(source, 2);
		break;
	}
}

// Store 1401FF8F0  gfx_d3d/r_state.cpp:659
// A code matrix from one of its rows on, derived when it isn't current: first the matrix itself, then the form asked
// for as the transpose of its partner when that's current, otherwise as an inverse.
const float *R_GetCodeMatrix(GfxCmdBufSourceState *source, unsigned int sourceIndex, unsigned int firstRow)
{
	unsigned int matrixIndex = sourceIndex - 0x54;
	unsigned short matrixVersion = source->matrixVersions[matrixIndex >> 2];
	if (source->constVersions[sourceIndex] == matrixVersion)
		return source->matrices[matrixIndex][firstRow];
	unsigned int baseIndex = matrixIndex & ~3u;
	if (source->constVersions[0x54 + baseIndex] != matrixVersion)
	{
		R_DeriveCodeMatrix(source, baseIndex);
		if (matrixIndex == baseIndex)
			return source->matrices[matrixIndex][firstRow];
	}
	source->constVersions[sourceIndex] = matrixVersion;
	unsigned int transposeIndex = matrixIndex ^ 2;
	if (source->constVersions[0x54 + transposeIndex] == matrixVersion)
	{
		MatrixTranspose44(source->matrices[transposeIndex], source->matrices[matrixIndex]);
		return source->matrices[matrixIndex][firstRow];
	}
	unsigned int inverseIndex = matrixIndex ^ 1;
	if (source->constVersions[0x54 + inverseIndex] != matrixVersion)
	{
		MatrixTranspose44(source->matrices[baseIndex], source->matrices[inverseIndex]);
		source->constVersions[0x54 + inverseIndex] = matrixVersion;
	}
	MatrixInverse44(source->matrices[inverseIndex], source->matrices[matrixIndex]);
	return source->matrices[matrixIndex][firstRow];
}

// Store 140200320  gfx_d3d/r_state.cpp:742
// The image an r_colorMap or r_specularMap override stands for.
const GfxImage *R_OverrideGrayscaleImage(int setting, const dvar_t *dvar)
{
	(void)dvar;
	if (setting == 2)
		return data_144431A88;
	return setting == 0 ? data_144431A90 : data_144431AA8;
}

// Store 140200A80  gfx_d3d/r_state.cpp:1831
// The source state's copy of a render target's size and how its viewport is chosen.
void R_SetRenderTargetSize(GfxCmdBufSourceState *source, int newTargetId)
{
	source->viewportBehavior = data_140499608[newTargetId];
	source->renderTargetWidth = gfxRenderTargets[newTargetId].width;
	source->renderTargetHeight = gfxRenderTargets[newTargetId].height;
}

// One channel of a D3DCOLOR.
static inline unsigned char R_ColorByte(float value)
{
	int byte = (int)floor(value * 255.0f + 0.5f);
	if (byte > 255)
		byte = 255;
	return byte > 0 ? byte : 0;
}

// Store 1401FEE70  gfx_d3d/r_state.cpp (IW4 PC: R_ClearScreen)
// Clears what whichToClear says (D3DCLEAR_TARGET 1, ZBUFFER 2, STENCIL 4) of the bound targets: all of them, or only a
// viewport's rectangle.
void R_ClearScreen(IDirect3DDevice9 *device, unsigned char whichToClear, const float *color, float depth,
	unsigned char stencil, const GfxViewport *viewport)
{
	unsigned int packed = R_ColorByte(color[3]) << 24 | R_ColorByte(color[0]) << 16 | R_ColorByte(color[1]) << 8
		| R_ColorByte(color[2]);
	RECT rect;
	if (viewport)
	{
		rect.left = viewport->x;
		rect.top = viewport->y;
		rect.right = viewport->x + viewport->width;
		rect.bottom = viewport->y + viewport->height;
	}
	device->lpVtbl->Clear(device, viewport != nullptr, viewport ? &rect : nullptr, whichToClear, packed, depth, stencil);
}
