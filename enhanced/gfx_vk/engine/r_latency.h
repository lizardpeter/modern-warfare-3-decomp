// gfx_vk/engine/r_latency.h: the low latency modes in MW3's frame (P0042; docs/vulkan.md "Low latency"), for the renderer's
// replacements and the late latch. The main thread's side is enhanced/frame_latency.h.
#pragma once

#include "vk_latency.h"

// ---- the frame's number --------------------------------------------------------------------------------------------
// Every frame of the game has a number, one up from the last, given at its start on the main thread. It goes with the frame
// through the hand-over to the render thread's submission and present.
// - The main thread, while it builds a frame: R_LatencyFrame().
// - The render thread, from RB_BeginFrame to the present: gfxVkLatency.drawn. 0 when what it draws isn't a frame of the game's
//   (a loading screen drawn again).
// - Right before the frame's last submission: gfxVkLatency.latch (vk_latency.h), for the late latch to set.
u64 R_LatencyFrame();
// When (microseconds of Sys_Microseconds) that frame read the mouse; 0 when it is too long ago or hasn't.
double R_LatencyInputTime(u64 frame);

// ---- the replacements' calls ---------------------------------------------------------------------------------------
void Vk_RegisterLatencyDvars();
void Vk_ShutdownLatency();                      // before the device goes, on the main thread
void Vk_LatencyHandsOver();                     // sub_1401DF650: the front end's work is done up to here
void Vk_LatencyHandedOver(int swapFrame);       // and this is the frame's place in the engine's own count
void Vk_LatencyTaken(int swapFrame);            // RB_BeginFrame
void Vk_LatencyDone();                          // the render thread is done with it
