// gfx_d3d/r_init.h, as far as the reconstruction needs it: the main thread's frame wait (R_SyncGpu) and its state.
#pragma once

// Frame counters: the front end (main thread) hands frames to the back end; the GPU's progress is read back from
// event queries (sub_1401E04D0). Another thread advances them, so they are read fresh each time.
extern volatile int g_frontEndSwapFrame;
extern volatile int g_gpuSwapFrame;
extern int g_maxFpsWaitTime;          // Com_Frame's com_maxfps wait in ms, consumed by R_SyncGpu
extern int g_waitRendererTime;        // the millisecond R_FinishWaitRenderer waits for
extern int g_beginSmpFrameTime;
extern int g_beginSmpFrameTimeValid;
extern int g_prevBeginSmpFrameTime;
extern int g_renderCompleteTime;
extern int g_sceneUpdateSound;        // scene.updateSound
extern double msecPerRawTimerTick;

typedef int (*WorkCallback)(unsigned long long deadlineTsc);

extern unsigned int sub_14033CFE0();  // Sys_Milliseconds
bool R_CheckLostDevice();
void sub_1401E04D0();                 // advances g_gpuSwapFrame past the frames whose event queries have signalled
int Sys_IsRendererReady2();
void CL_UpdateSound();
void R_ProcessWorkerCmdsWithTimeout(int (*finished)(), int processWhileWaiting);
int R_FinishGpuSync();
int R_FinishWaitRenderer();

void R_SyncGpu(WorkCallback workCallback);
