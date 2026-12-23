// Vulkan's versions of gfx_d3d/r_state.cpp's functions (engine.h): the scissor, the viewport and the render targets.
//
// That sRGB writes are off stands in GfxCmdBufState: each draw gives the device what it says.

#include <math.h>

#include "engine.h"

// For R_HW_SetScissor (Store 1402002A0).
extern "C" void Vk_R_HW_SetScissor(GfxCmdBufState *state, const GfxViewport *scissor)
{
	VkTargets_SetScissor(scissor->x, scissor->y, scissor->width, scissor->height);
	state->scissorX = scissor->x;
	state->scissorY = scissor->y;
	state->scissorW = scissor->width;
	state->scissorH = scissor->height;
}

// For R_HW_DisableScissor (Store 1401FFDD0).
extern "C" void Vk_R_HW_DisableScissor(GfxCmdBufState *state)
{
	VkTargets_SetScissorTest(false);
	state->scissorX = 0;
	state->scissorY = 0;
	state->scissorW = 0x1000;
	state->scissorH = 0x1000;
}

// For R_HW_EnableScissor2D (Store 1401FFE20).
extern "C" void Vk_R_HW_EnableScissor2D(GfxCmdBufState *state, const GfxViewport *scissor)
{
	VkTargets_SetScissorTest(true);
	Vk_R_HW_SetScissor(state, scissor);
}

// For R_HW_EnableScissor (Store 1401FFE60).
extern "C" void Vk_R_HW_EnableScissor(GfxCmdBufContext context, const GfxViewport *scissor)
{
	sub_1401FF360(context);
	Vk_R_HW_EnableScissor2D(context.state, scissor);
}

// The viewport kept in the state with its depth range, then the scissor rectangle again (every viewport change does both).
static void SetViewportAndScissor(const GfxCmdBufState *state)
{
	VkTargets_SetViewport(state->viewport.x, state->viewport.y, state->viewport.width, state->viewport.height,
		state->depthRangeNear, state->depthRangeFar);
	VkTargets_SetScissor(state->scissorX, state->scissorY, state->scissorW, state->scissorH);
}

// For R_ChangeDepthRange (Store 1401FE7D0): the scene's depths are 1/64 to 1, the view model's 0 to 1/64.
extern "C" void Vk_R_ChangeDepthRange(GfxCmdBufState *state, int depthRangeType)
{
	state->depthRangeType = depthRangeType;
	state->depthRangeNear = depthRangeType == 0 ? 0.015625f : 0.0f;
	state->depthRangeFar = depthRangeType == 0 ? 1.0f : 0.015625f;
	SetViewportAndScissor(state);
}

// For R_SetViewport (Store 1402010F0).
extern "C" void Vk_R_SetViewport(GfxCmdBufState *state, const GfxViewport *viewport)
{
	if (viewport->x == state->viewport.x && viewport->y == state->viewport.y && viewport->width == state->viewport.width
		&& viewport->height == state->viewport.height)
		return;
	state->viewport = *viewport;
	SetViewportAndScissor(state);
}

// For R_SetRenderTarget (Store 1402008D0).
extern "C" void Vk_R_SetRenderTarget(GfxCmdBufContext context, int newTargetId)
{
	GfxCmdBufState *state = context.state;
	const int oldTargetId = state->renderTargetId;
	if (newTargetId == oldTargetId)
		return;
	if (state->activeStateBits[0] >> 30 & 1)  // sRGB writes
	{
		state->refStateBits[0] &= 0xBFFFFFFF;
		state->activeStateBits[0] &= 0xBFFFFFFF;
	}
	const GfxRenderTarget *target = &gfxRenderTargets[newTargetId];
	for (unsigned int samplerIndex = 0; target->image && samplerIndex < 20; ++samplerIndex)
	{
		if (state->samplerImage[samplerIndex] != target->image)
			continue;
		VkState_SetTexture(samplerIndex < 16 ? samplerIndex : samplerIndex + 0xF1, nullptr);
		state->samplerImage[samplerIndex] = nullptr;
	}
	if (oldTargetId == 16 || gfxRenderTargets[oldTargetId].color != target->color)
	{
		VkTargets_SetColor(0, VkTextureOf(target->color), target->width, target->height);
		state->viewport.x = 0;
		state->viewport.y = 0;
		state->viewport.width = target->width;
		state->viewport.height = target->height;
		state->depthRangeType = -1;
		state->depthRangeNear = 0.0f;
		state->depthRangeFar = 1.0f;
	}
	if (oldTargetId == 16 || gfxRenderTargets[oldTargetId].depthStencil != target->depthStencil)
		VkTargets_SetDepthStencil(VkTextureOf(target->depthStencil));
	state->renderTargetId = newTargetId;
	context.source->viewMode = 0;
	context.source->viewportIsDirty = true;
}

// One channel of a D3DCOLOR.
static inline unsigned char R_ColorByte(float value)
{
	int byte = (int)floor(value * 255.0f + 0.5f);
	if (byte > 255)
		byte = 255;
	return byte > 0 ? byte : 0;
}

// For R_ClearScreen (Store 1401FEE70).
extern "C" void Vk_R_ClearScreen(IDirect3DDevice9 *, unsigned char whichToClear, const float *color, float depth,
	unsigned char stencil, const GfxViewport *viewport)
{
	const unsigned int packed = (unsigned int)R_ColorByte(color[3]) << 24 | R_ColorByte(color[0]) << 16
		| R_ColorByte(color[1]) << 8 | R_ColorByte(color[2]);
	RECT rect;
	if (viewport)
		rect = {viewport->x, viewport->y, viewport->x + viewport->width, viewport->y + viewport->height};
	VkTargets_Clear(whichToClear, viewport ? &rect : nullptr, viewport != nullptr, packed, depth, stencil,
		gfxCmdBufState.activeStateBits[0] >> 30 & 1);
}
