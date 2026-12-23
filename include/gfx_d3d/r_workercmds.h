// gfx_d3d/r_workercmds.h, as far as the reconstruction needs it.
#pragma once

// One type of worker command's queue (WorkerCmds, as far as read). The types' names are at 14055FFB0: 12 "fx pass 4",
// 15 "smodelcache", 16 "skin model", 19 "cell glass", 20 "glass light", 21 "glass verts", 22 "mark verts", 24 "fx verts".
struct WorkerCmds
{
	char unknown0[0xC];
	volatile int inSize;   // commands added and not yet finished
	volatile int outSize;  // commands waiting to be taken
	char unknown14[0x80 - 0x14];
};
static_assert(sizeof(WorkerCmds) == 0x80, "WorkerCmds (Store)");
extern WorkerCmds g_workerCmds[25];

int R_EndFencePending();
int R_EndFenceBusy(void *data);
int R_MarkDrawPending(void *data);
int R_GenerateGlassVertsNeedsToWait(void *data);
