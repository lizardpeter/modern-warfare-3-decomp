// sources: rb_state.cpp vk_frame.cpp vk_resources_engine.cpp
// The scissor rectangle (Vk_R_HW_SetScissor): recorded in the engine's state, the frame started by the first use.
#include "check.h"

extern "C" void Vk_R_HW_SetScissor(GfxCmdBufState *state, const GfxViewport *scissor);

int main()
{
	if (!StartVulkan())
		return 1;
	static GfxCmdBufState state;
	const GfxViewport rect = {3, 5, 20, 11};
	const u64 before = gfxVk.frameNumber;
	Vk_R_HW_SetScissor(&state, &rect);
	CHECK(state.scissorX == 3 && state.scissorY == 5 && state.scissorW == 20 && state.scissorH == 11, "the state kept %d %d %d %d",
		state.scissorX, state.scissorY, state.scissorW, state.scissorH);
	CHECK(gfxVk.frames[gfxVk.frame].cmd && gfxVk.frameNumber >= before, "no frame started");
	CHECK(VkRecording() == VkRecording(), "a second use started another");
	CHECK(VkCommands() == gfxVk.frames[gfxVk.frame].cmd, "not the frame's commands");
	VkRecording()->End();
	CHECK(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);
	return Finish("scissor");
}
