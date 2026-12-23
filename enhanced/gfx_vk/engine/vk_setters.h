// gfx_vk/engine/vk_setters.h: the engine's small setters, which the compiler put into every function that draws. Each was a
// change of the engine's cache and a call of the device; with Vulkan the draw reads the caches (engine.h), so the first is
// all that is left of most. The replacements in vk_state.cpp, vk_shade.cpp and vk_surfaces.cpp share them.
#pragma once

#include "engine.h"

inline void VkSetStream(GfxCmdBufPrimState *state, u32 index, IDirect3DVertexBuffer9 *vb, u32 offset, u32 stride)
{
	state->streams[index].vb = vb;
	state->streams[index].offset = offset;
	state->streams[index].stride = stride;
}

// R_SetStreamSource: a buffer on stream 0, nothing on stream 1.
inline void VkSetOneStream(GfxCmdBufPrimState *state, IDirect3DVertexBuffer9 *vb, u32 offset, u32 stride)
{
	VkSetStream(state, 0, vb, offset, stride);
	VkSetStream(state, 1, nullptr, 0, 0);
}

inline void VkSetIndexBuffer(GfxCmdBufPrimState *state, IDirect3DIndexBuffer9 *ib)
{
	state->indexBuffer = ib;
}

inline void VkDrawTriangles(const GfxCmdBufPrimState *state, const GfxDrawPrimArgs *args)
{
	VkDraw_Indexed(state, (u32)args->baseIndex, (u32)args->triCount);
}

// R_HW_SetSamplerState: the states the sampler has now, as the cache keeps them. An anisotropy of 0 or 1 was never given to
// Direct3D, whose sampler kept the last one.
inline u32 VkSetSamplerState(u32 sampler, u32 samplerState, u32 oldSamplerState)
{
	if ((samplerState & 0xFF) < 2)
		samplerState = (oldSamplerState & 0xFF) | (samplerState & 0xFFFFFF00);
	VkState_SetSampler(sampler, samplerState);
	return samplerState;
}

// A depth bias in Direct3D's units from the game's settings: twice the constant part on a device without a slope scaled one.
inline void VkSetPolygonOffset(float scale, float bias)
{
	if (g_slopeScaleDepthBias)
		VkState_SetDepthBias(bias, scale);
	else
		VkState_SetDepthBias(bias + bias, 0.0f);
}
