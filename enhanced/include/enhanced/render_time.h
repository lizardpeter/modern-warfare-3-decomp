// enhanced/render_time.h: the fractional render time (P0032, enhanced/client_mp/cl_main_mp.cpp).
#pragma once

// cls.realtime in microseconds: its milliseconds plus how far past com_frameTime the frame really started (0..999),
// measured right after the frame wait.
long long CL_RealtimeUs();

// The render time T_r in ms: cl.serverTime plus that fraction, with CL_SetCGameTime's small corrections spread over a
// snapshot interval and never going back. Computed once per frame, after CL_SetCGameTime.
double CL_RenderTime();

// T_r - cl.serverTime: what presentation adds to cg.time (0 before the first frame).
double CL_RenderTimeOffset();
