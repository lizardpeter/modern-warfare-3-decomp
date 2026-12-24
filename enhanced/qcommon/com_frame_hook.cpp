// enhanced/qcommon/com_frame_hook.cpp: the frame's waits before its input (P0048).
//
// Com_Frame (Store 14026C230) runs the frame inside its setjmp by calling Com_Frame_Try_Block_Function. The loader points
// that one call here (tools/runtime_link.py CALL_HOOKS): with Vulkan the frame first waits for all it has to wait for
// (enhanced/gfx_vk/engine/r_latency.cpp), then reads the keys, the clock and the mouse. Without Vulkan nothing is added. The
// original function keeps its code and unwind records; this file is built with unwind tables of its own.
#include "enhanced/frame_latency.h"

void Com_Frame_Try_Block_Function();

extern "C" void Enhanced_ComFrame()
{
	R_LatencyFrameStart();
	Com_Frame_Try_Block_Function();
}
