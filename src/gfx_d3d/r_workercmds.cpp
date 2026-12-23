// gfx_d3d/r_workercmds.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_workercmds.h"
#include "gfx_d3d/rb_backend.h"

// Whether the GPU is still drawing the last frame this back end data was used for: its fence is out. A lost device or
// no fence counts as done.
static inline int R_IsEndFencePending()
{
	IDirect3DQuery9 *fence = data_144440B80->endFence;
	if (!fence)
		return 0;
	int data;
	return fence->lpVtbl->GetData(fence, &data, sizeof(data), 1) == 1;  // D3DGETDATA_FLUSH; S_FALSE
}

// Store 14020A280  gfx_d3d/r_workercmds.cpp:326 (the PC version)
int R_EndFencePending()
{
	return R_IsEndFencePending();
}

// The worker command types' checks: whether a command must wait. These are the types that write into vertex buffers the
// GPU may still be reading.

// Store 140209DF0  gfx_d3d/r_workercmds.cpp:423 (the PC version)
int R_EndFenceBusy(void *data)
{
	(void)data;
	return R_IsEndFencePending();
}

// Store 140209D20  gfx_d3d/r_workercmds.cpp:289 (the PC version)
// Mark vertices: after the effects' fourth pass, which adds marks.
int R_MarkDrawPending(void *data)
{
	(void)data;
	if (g_workerCmds[12].inSize > 0)
		return 1;
	return R_IsEndFencePending();
}

// Store 140209E50  gfx_d3d/r_workercmds.cpp:460 (the PC version)
// Glass vertices: after the glass cells' culling and the glass lighting.
int R_GenerateGlassVertsNeedsToWait(void *data)
{
	(void)data;
	if (g_workerCmds[19].inSize > 0 || g_workerCmds[20].inSize > 0)
		return 1;
	return R_IsEndFencePending();
}
