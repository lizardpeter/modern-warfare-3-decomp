// Vulkan's versions of gfx_d3d/r_state.cpp's functions (engine.h): render states, samplers, streams and the draw. The
// render states themselves come from the two state words at the draw (d3d9_state.h), so what is left here is how the engine
// keeps them. Scissor: rb_state.cpp.

#include <string.h>

#include "vk_setters.h"
#include "gfx_d3d/r_init.h"
#include "qcommon/dvar.h"

// The part of R_ForceSetPolygonOffset (Store 1401FF6E0) for a state word that names an offset class.
static void ForceSetPolygonOffset(u32 stateBits1)
{
	const u32 offsetClass = stateBits1 & 0x30;
	if (offsetClass == 0x30)  // the shadow maps' own, which are set where they are drawn
		return;
	const float classScale = (float)(offsetClass >> 4);
	const float bias = classScale * r_polygonOffsetBias->current.value * r_polygonOffsetBiasMult->current.value * (1.0f / 65536.0f);
	VkSetPolygonOffset(classScale * r_polygonOffsetScale->current.value, bias);
}

// For R_ChangeState_0 (Store 1401FE9A0).
extern "C" void Vk_R_ChangeState_0(GfxCmdBufState *state, unsigned int stateBits0)
{
	u32 changed = stateBits0 ^ state->activeStateBits[0];
	if (!changed && !((stateBits0 ^ state->refStateBits[0]) & 0x7000700))
		return;
	if (stateBits0 & 0x800)  // no alpha test: its function stays what it was
	{
		stateBits0 |= state->activeStateBits[0] & 0x3000;
		changed &= ~0x3000u;
	}
	if (changed & 0x3000)
		state->alphaRef = (stateBits0 & 0x3000) == 0x1000 ? 0 : 0x80;
	if (!(stateBits0 & 0x700))  // no blending: so do the blend's fields
		stateBits0 ^= (stateBits0 ^ state->activeStateBits[0]) & 0x7FF07FF;
	else if (!(stateBits0 & 0x7000000))  // alpha blended like colour
		stateBits0 = (stateBits0 & 0xF800FFFF) | (stateBits0 & 0x7FF) << 16;
	state->activeStateBits[0] = stateBits0;
}

// For R_ChangeState_1 (Store 1401FEBE0).
extern "C" void Vk_R_ChangeState_1(GfxCmdBufState *state, unsigned int stateBits1)
{
	const u32 changed = stateBits1 ^ state->activeStateBits[1];
	if (!changed)
		return;
	if (stateBits1 & 2)  // no depth test: its function stays
		stateBits1 |= state->activeStateBits[1] & 0xC;
	if (changed & 0x30)
		ForceSetPolygonOffset(stateBits1);
	if (!(stateBits1 & 0x40))  // no stencil: so do its fields
		stateBits1 = ((stateBits1 ^ state->activeStateBits[1]) & 0x7F) ^ state->activeStateBits[1];
	if (!(stateBits1 & 0x80))  // one-sided: the back faces' are the front's
		stateBits1 = (stateBits1 & 0xFFFFF) | (stateBits1 & 0xFFF00) << 12;
	state->activeStateBits[1] = stateBits1;
}

// For sub_140200660: the states Direct3D 9 has to be told once. Vulkan's separate alpha blending and two-sided stencil are
// always on, and the depth test comes with each draw's state words.
extern "C" void Vk_sub_140200660(IDirect3DDevice9 *)
{
}

// For R_HW_SetSamplerState (Store 140200110).
extern "C" unsigned int Vk_R_HW_SetSamplerState(IDirect3DDevice9 *, unsigned int sampler, unsigned int samplerState,
	unsigned int oldSamplerState)
{
	return VkSetSamplerState(sampler, samplerState, oldSamplerState);
}

// For R_SetSampler (Store 140200AC0).
extern "C" void Vk_R_SetSampler(GfxCmdBufContext context, unsigned int samplerIndex, unsigned char samplerState,
	const GfxImage *image)
{
	GfxCmdBufState *state = context.state;
	const u32 index = samplerIndex & 0x7FFFFFFF;
	const bool vertexSampler = samplerIndex >> 31;
	const u32 arrayIndex = vertexSampler ? index + 0x10 : index;
	const u32 sampler = vertexSampler ? index + 0x101 : index;
	if (state->samplerImage[arrayIndex] != image)
	{
		state->samplerImage[arrayIndex] = image;
		VkState_SetTexture(sampler, image->texture);
	}
	const u32 srgb = (image->flags & 1) << 26;
	if (state->samplerState[arrayIndex] == samplerState && (state->decodedSamplerState[arrayIndex] & 0x4000000) == srgb)
		return;
	state->samplerState[arrayIndex] = samplerState;
	const u32 decoded = ((((samplerState & 0x80) | 0x54) * 2 | (samplerState & 0x40)) * 2 | (samplerState & 0x20)) << 16
		| s_decodeSamplerFilterState[samplerState & 0x1F] | srgb;
	const u32 old = state->decodedSamplerState[arrayIndex];
	if (old != decoded)
		state->decodedSamplerState[arrayIndex] = VkSetSamplerState(sampler, decoded, old);
}

// For R_DisableSampler (Store 1401FF230): 16-19 are the vertex samplers.
extern "C" void Vk_R_DisableSampler(GfxCmdBufState *state, unsigned int samplerIndex)
{
	VkState_SetTexture(samplerIndex < 16 ? samplerIndex : samplerIndex + 0xF1, nullptr);
	state->samplerImage[samplerIndex] = nullptr;
}

// For R_ClearAllStreamSources (Store 1401FEDF0).
extern "C" void Vk_R_ClearAllStreamSources(GfxCmdBufPrimState *state)
{
	VkSetOneStream(state, nullptr, 0, 0);
}

// For R_SetStreamSource (Store 1401BA5A0).
extern "C" void Vk_R_SetStreamSource(GfxCmdBufPrimState *state, IDirect3DVertexBuffer9 *vb, unsigned int offset,
	unsigned int stride)
{
	VkSetOneStream(state, vb, offset, stride);
}

// For sub_140200760: a dynamic mesh's vertices.
extern "C" void Vk_sub_140200760(GfxCmdBufState *state, const GfxMeshData *mesh)
{
	VkSetOneStream(&state->prim, mesh->vbBuffer, 0, mesh->vertSize);
}

// For R_DrawIndexedPrimitive (Store 1401FF320).
extern "C" void Vk_R_DrawIndexedPrimitive(GfxCmdBufPrimState *state, const GfxDrawPrimArgs *args)
{
	VkDrawTriangles(state, args);
}

// For sub_1401FF360: the 3D view, and its viewport when that has to be set again. The original has the viewport's three
// functions inlined; they are the same ones.
extern "C" void Vk_sub_1401FF360(GfxCmdBufContext context)
{
	GfxCmdBufSourceState *source = context.source;
	R_Set3D(source);
	if (!source->viewportIsDirty)
		return;
	GfxViewport viewport;
	R_GetViewport(source, &viewport);
	R_SetViewport(context.state, &viewport);
	R_UpdateViewport(source, &viewport);
}

// For R_InitCmdBufState (Store 140201DD0). The original sets every render state to the default words'
// (sub_140200340); of those only the depth bias isn't read from the words by the draw.
extern "C" void Vk_R_InitCmdBufState(GfxCmdBufState *state)
{
	IDirect3DDevice9 *device = state->prim.device;
	memset(state, 0, sizeof(*state));
	state->prim.device = device;
	state->activeStateBits[0] = state->refStateBits[0] = 0x18004800;
	state->activeStateBits[1] = state->refStateBits[1] = 2;
	state->depthRangeType = -1;
	state->depthRangeNear = 0.0f;
	state->depthRangeFar = 1.0f;
	state->renderTargetId = 16;
	ForceSetPolygonOffset(state->activeStateBits[1]);
	const u32 decoded = s_decodeSamplerFilterState[1] | 0x1500000;  // the decoded state of sampler state 1
	float mipBias;
	memcpy(&mipBias, &dx.mipBias, sizeof(mipBias));
	VkState_SetMipBias(mipBias);
	for (u32 i = 0; i < data_14443269C; ++i)
	{
		VkState_SetSampler(0x101 + i, decoded);
		state->samplerState[16 + i] = 1;
		state->decodedSamplerState[16 + i] = decoded;
	}
	for (u32 i = 0; i < data_144432698; ++i)
	{
		VkState_SetSampler(i, decoded);
		state->samplerState[i] = 1;
		state->decodedSamplerState[i] = decoded;
	}
	state->pixelShader = (const MaterialPixelShader *)0xFFFFFFFFull;
	state->prim.vertexDecl = (IDirect3DVertexDeclaration9 *)~0ull;
	state->scissorW = 0x1000;
	state->scissorH = 0x1000;
}

// For sub_1401B8160, sub_1401B8190 and sub_1401B81C0: a shader or declaration about to be released isn't left in force.
extern "C" void Vk_sub_1401B8160()
{
	gfxCmdBufState.pixelShader = nullptr;
}

extern "C" void Vk_sub_1401B8190()
{
	gfxCmdBufState.prim.vertexDecl = nullptr;
}

extern "C" void Vk_sub_1401B81C0()
{
	gfxCmdBufState.vertexShader = nullptr;
}
