// Vulkan's versions of gfx_d3d/r_state.cpp's functions (engine.h): the states the engine sets on the device directly.

#include "engine.h"

// For R_HW_SetScissor (Store 1402002A0).
extern "C" void Vk_R_HW_SetScissor(GfxCmdBufState *state, const GfxViewport *scissor)
{
	const int rect[4] = {scissor->x, scissor->y, scissor->width, scissor->height};
	if (GfxDevice *device = VkRecording())
		device->SetScissor(rect);
	state->scissorX = scissor->x;
	state->scissorY = scissor->y;
	state->scissorW = scissor->width;
	state->scissorH = scissor->height;
}
