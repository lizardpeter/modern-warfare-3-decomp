// client_mp/cl_main_mp.cpp: the client's per-frame clock, in progress.
#include "client_mp/client_mp.h"

#include "gfx_d3d/r_init.h"

extern int g_doLiveFrameHack;       // 1411D0B48: the first frame skips Live_Frame
extern int com_frameTime;           // Com_Frame's time for this frame (the end of its com_maxfps wait)
extern int old_com_frameTime;       // the previous frame's
void Live_Frame(int msec);
void IN_Frame();

// 82348000 client_mp/cl_main_mp.cpp:4151  Store 1400CF880
// Once per client frame, from Com_Frame after the server's frame: the online services, then the frame wait
// (R_SyncGpu: the GPU at most a frame behind, com_maxfps) and the mouse, unless this frame ran them already; then the
// client's clocks advance by Com_Frame's msec (cls.realtime) and com_frameTime's step (frame_msec, 1 to 200).
void CL_RunOncePerClientFrame(int msec, float frametime_base)
{
	if (!g_doLiveFrameHack)
		g_doLiveFrameHack = 1;
	else
		Live_Frame(msec);
	if (!cls.gpuSyncedPrevFrame)
	{
		cls.gpuSyncedPrevFrame = true;
		R_SyncGpu(nullptr);
	}
	if (!cls.inputUpdatedPrevFrame)
		IN_Frame();
	cls.frametime_base = frametime_base;
	cls.frametime = msec;
	cls.gpuSyncedPrevFrame = false;
	unsigned int step = (unsigned int)(com_frameTime - old_com_frameTime);
	cls.inputUpdatedPrevFrame = false;
	cls.realtime += msec;
	frame_msec = step;
	if (!step)
		frame_msec = 1;
	else if (step > 200)
		frame_msec = 200;
	old_com_frameTime = com_frameTime;
}

// 823466B8  client_mp/cl_main_mp.cpp:6958  Store 1400CFF80
void CL_SyncGpu(WorkCallback workCallback)
{
	cls.gpuSyncedPrevFrame = true;
	R_SyncGpu(workCallback);
}

// 82342030  client_mp/cl_main_mp.cpp:1211  Store 1400CA9A0
bool CL_AnyLocalClientsRunning()
{
	for (const clientUIActive_t &client : clientUIActives)
	{
		if (client.isRunning)
			return true;
	}
	return false;
}
