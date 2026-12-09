// enhanced/clock.h: the high-resolution game clock (P0032, enhanced/win32/win_clock.cpp).
#pragma once

// Microseconds since the clock's first read, from the performance counter; any thread.
long long Sys_Microseconds();

// Sys_Milliseconds' value without starting the clock: false until the game's first Sys_Milliseconds (P0024's raw key
// times, taken on another thread, mustn't set the game's base).
bool Sys_MillisecondsIfStarted(int *ms);
