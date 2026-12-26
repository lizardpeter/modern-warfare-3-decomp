// gfx_d3d/r_rendercmds.cpp: the Store's front-end/back-end handoff.
// Keep the PC's event ownership and notification order, including its two
// separate acknowledgement waits when the last remote update ends.
#include "gfx_d3d/r_frame_commands.h"
#include "gfx_d3d/r_rendercmds_2d.h"
#include "gfx_d3d/r_buffers.h"
#include "qcommon/common.h"
#include "qcommon/threads.h"
#include "universal/q_shared.h"

extern const dvar_t *r_smp_backend;
extern bool data_14442F448;           // r_glob.mainThreadHasOwnership
extern bool data_144435C20;           // suppress frame execution
extern volatile int data_14132F8A4;   // incremented around the second acknowledgement sleep
extern int data_1444325F8[2];         // rg.viewInfoCount and rg.pipInfoCount
extern int data_144432614;            // skin cache threshold reached
extern unsigned int g_frameIndex;
extern int g_databaseReady2;
extern GfxCmdArray data_144760D00[2];

void GenerateLightGridBasisDirs();
void R_InitModelLightingGlobals();
void *R_AllocGlobalVariable(unsigned int size, const char *name);
void R_InitSceneBuffers();
void sub_1401EA590();
void sub_1401CEE50();
void *sub_14030D610(unsigned long long size, const char *name);
bool Sys_SpawnRenderThread(void (*entry)(unsigned int));
void RB_RenderThread(unsigned int threadContext);
bool Sys_IsRenderThread();
void Sys_ReleaseThreadOwnership();
void Sys_NotifyRenderer();
int Sys_IsDatabaseReady2();
int Sys_IsRendererReady();
void Sys_WakeRenderer(void *data);
void R_UpdateActiveWorkerThreads();

// 82764DB8  gfx_d3d/r_rendercmds.cpp:170  Store 1401F4DD0
void R_InitRenderCommands()
{
	data_144440B8C = 0x18000;
	GenerateLightGridBasisDirs();
	R_InitModelLightingGlobals();
	for (GfxCmdArray &list : data_144760D00)
		list.cmds = (unsigned char *)R_AllocGlobalVariable(data_144440B8C, "rendercmds");
	R_InitSceneBuffers();
	sub_1401E8DE0();
}

// 82764E78  gfx_d3d/r_rendercmds.cpp:218  Store 1401F54B0 (R_ShutdownRenderCommands)
void sub_1401F54B0()
{
	sub_1401EA590();
	for (GfxBackEndData &data : data_144440C00)
	{
		if (data.commands)
			sub_14030D600(data.commands->cmds);
	}
	sub_1401CEE50();
}

// Store 1401F4E70  gfx_d3d/r_rendercmds.cpp. One allocation for each back-end frame.
void R_InitTempSkinBuf()
{
	for (GfxBackEndData &data : data_144440C00)
		data.tempSkinBuf = sub_14030D610(0x480000, "temp skin");
}

// Store 1401F5500  gfx_d3d/r_rendercmds.cpp. A slot without an allocation keeps its count.
void R_ShutdownTempSkinBuf()
{
	for (GfxBackEndData &data : data_144440C00)
	{
		if (data.tempSkinBuf)
		{
			sub_14030D600(data.tempSkinBuf);
			data.tempSkinBuf = nullptr;
			data.tempSkinUsed = 0;
		}
	}
}

// 82765A10  gfx_d3d/r_rendercmds.cpp:840  Store 1401F4E40
void R_InitRenderThread()
{
	if (!Sys_SpawnRenderThread(RB_RenderThread))
		Com_Error(ERR_FATAL, "Failed to create render thread");
}

// 82765A58  gfx_d3d/r_rendercmds.cpp:849  Store 1401F5560 (R_SyncRenderThread)
void sub_1401F5560()
{
	if (!Sys_IsRenderThread() && data_14442F449 && !data_14442F448)
	{
		sub_140288EE0();
		data_14442F448 = true;
	}
}

// 82765E50  gfx_d3d/r_rendercmds.cpp:973  Store 1401F5280
void R_ReleaseThreadOwnership()
{
	if (data_14442F449 && data_14442F448)
	{
		Sys_ReleaseThreadOwnership();
		data_14442F448 = false;
	}
}

// 82765FC8  gfx_d3d/r_rendercmds.cpp:1073  inlined in the Store
static void R_WakeRenderer()
{
	R_ProcessWorkerCmdsWithTimeout(Sys_IsRendererReady, 1);
	Sys_WakeRenderer(data_144440B80);
}

// 82766078  gfx_d3d/r_rendercmds.cpp:1091  Store 1401F4EC0
void R_IssueRenderCommandsBegin(unsigned int drawType)
{
	data_144440B80->renderFromBackEnd =
		r_smp_backend->current.enabled && sys_smp_allowed->current.enabled && !data_14442F44A;
	data_144440B80->frameFlags = drawType;
	if (data_144435C20)
		return;
	if (drawType & 2)
		sub_1401DF650();
	if (data_144440B80->renderFromBackEnd)
	{
		g_databaseReady2 = Sys_IsDatabaseReady2();
		if (g_databaseReady2)
			R_WakeRenderer();
	}
}

// 82766190  gfx_d3d/r_rendercmds.cpp:1129  Store 1401F50D0
void R_IssueRenderCommandsShadow()
{
	data_144440B80->shadowReady = 1;
}

// 827661A8  gfx_d3d/r_rendercmds.cpp:1138  Store 1401F50B0
void R_IssueRenderCommandsOpaque()
{
	data_144440B80->opaqueReady = 1;
}

// 827661D8  gfx_d3d/r_rendercmds.cpp:1156  Store 1401F4F80
void R_IssueRenderCommandsEnd()
{
	int renderFromBackEnd = data_144440B80->renderFromBackEnd;
	data_144440B80->finishReady = 1;
	if (renderFromBackEnd && !g_databaseReady2)
		R_WakeRenderer();
	if (Sys_IsMainThread())
		R_UpdateActiveWorkerThreads();
	data_144432614 = (unsigned int)data_144440B80->skinnedCacheVb->used >= 0x410000;
	sub_1401E8DE0();

	GfxBackEndData *data = data_144440B80;
	data_144440B80 = nullptr;
	if (renderFromBackEnd)
		R_ReleaseThreadOwnership();
	else if (!data_144435C20)
	{
		if (Sys_IsMainThread())
			sub_1401F5560();
		if (R_CheckLostDevice())
		{
			RB_BeginFrame(data);
			RB_Draw3D();
			RB_CallExecuteRenderCommands();
			RB_EndFrame(data->frameFlags);
		}
	}
}

// 827664A8  gfx_d3d/r_rendercmds.cpp:1267  Store 1401F51E0
void R_PreAbortRenderCommands()
{
	if (data_144440B80)
		data_144440B80->abortReady = 1;
}

// 82766510  gfx_d3d/r_rendercmds.cpp:1283  Store 1401F3630 (R_AbortRenderCommands)
void sub_1401F3630()
{
	sub_1401E8DE0();
	data_1444325F8[0] = 0;
	data_1444325F8[1] = 0;
	data_144440B80 = nullptr;
}

// 82767030  gfx_d3d/r_rendercmds.cpp:1565  Store 1401F48C0
void R_BeginSharedCmdList()
{
	data_144440B80->cmds = s_cmdList->cmds + s_cmdList->usedTotal;
}

// 82769B60  gfx_d3d/r_rendercmds.cpp:2786  Store 1401F48E0
void R_EndFrame()
{
	R_AddCmdEndOfList();
	GfxCmdArray *list = data_144440B80->commands;
	list->usedTotal = 0;
	list->usedCritical = 0;
	list->lastCmd = nullptr;
	g_frameIndex = (g_frameIndex - 1) & 1;
	data_1444325F8[0] = 0;
	data_1444325F8[1] = 0;
}

// 8276A6A8  gfx_d3d/r_rendercmds.cpp:3288  Store 1401F4870
void R_BeginRemoteScreenUpdate()
{
	if (!Sys_IsMainThread() || !data_14442F449)
		return;
	if (data_14442F450)
	{
		++data_14442F450;
		return;
	}
	data_14442F450 = 1;
	R_ReleaseThreadOwnership();
	Sys_NotifyRenderer();
}

// 8276A7A0  gfx_d3d/r_rendercmds.cpp:3320  Store 1401F4960
void R_EndRemoteScreenUpdate()
{
	if (!Sys_IsMainThread() || !data_14442F449)
		return;
	if (data_14442F450 != 1)
	{
		--data_14442F450;
		return;
	}
	data_14442F450 = 1;
	while (!data_14442F44C)
		Sys_Sleep(1);
	data_14442F44C = 0;
	--data_14442F450;
	do
	{
		++data_14132F8A4;
		Sys_Sleep(1);
		--data_14132F8A4;
	} while (!data_14442F44C);
	data_14442F44C = 0;
}

// 8276A938  gfx_d3d/r_rendercmds.cpp:3365  Store 1401F5200
void R_PushRemoteScreenUpdate(int nesting)
{
	for (; nesting; --nesting)
		R_BeginRemoteScreenUpdate();
}

// 8276AAA8  gfx_d3d/r_rendercmds.cpp:3379  Store 1401F50F0
int R_PopRemoteScreenUpdate()
{
	int nesting = data_14442F450;
	while (data_14442F450)
		R_EndRemoteScreenUpdate();
	return nesting;
}
