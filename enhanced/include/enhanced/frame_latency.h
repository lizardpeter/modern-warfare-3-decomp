// enhanced/frame_latency.h: the start of the game's frame with Vulkan, and what the low latency modes see of the frame on
// the main thread (P0042; enhanced/gfx_vk/engine/r_latency.cpp, docs/vulkan.md "Low latency"). Without Vulkan none of these
// does anything and the frame waits where the original's does.
#pragma once

// The main thread, first thing in Com_Frame: every wait of the frame, before it reads the keys, the clock and the mouse.
void R_LatencyFrameStart();
// The main thread, as it reads the mouse for the frame (IN_Frame).
void R_LatencyInputRead();
// A line for the player (cg_drawFPS 3): the mode in use and the measured time from input to the end of the GPU's work.
// False when Vulkan doesn't draw or nothing is measured yet.
bool R_LatencyText(char *text, int size);

// enhanced/gfx_d3d/r_init.cpp: the frame cap's parts, for whoever waits.
extern bool r_frameSynced;    // this frame's waits are over: R_SyncGpu, which the engine calls in the middle of it, returns
int R_MaxFps();               // Com_Frame's cap for this frame; 0: none
void R_WaitForFrameCap();     // until g_waitRendererTime and the cadence of R_MaxFps
void R_SleepTicks(long long ticks);  // of the performance counter: about that long, or a pause when it is nearly over
