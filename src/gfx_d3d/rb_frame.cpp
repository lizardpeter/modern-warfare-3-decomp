// gfx_d3d/rb_draw3d.cpp: drawing the views to the frame buffer.
#include "gfx_d3d/rb_draw3d.h"

#include <string.h>

// Store 1401B04E0  gfx_d3d/rb_draw3d.cpp:1527
int RB_IsOpaqueReady()
{
	if (data_14418F0F8->opaqueReady)
		return 1;
	RB_CheckSkipRemoteScreenUpdate();
	return 0;
}

// Store 1401B04B0  gfx_d3d/rb_draw3d.cpp:1542
int RB_IsEmissiveReady()
{
	if (data_14418F0F8->emissiveReady)
		return 1;
	RB_CheckSkipRemoteScreenUpdate();
	return 0;
}

static void RB_ClearShaderConstantState()
{
	memset(gfxCmdBufState.vertexShaderConstState, 0,
		sizeof(gfxCmdBufState.vertexShaderConstState) + sizeof(gfxCmdBufState.pixelShaderConstState));
}

// Store 1401B0510  gfx_d3d/rb_draw3d.cpp:1495
// Clear only the depth in the display viewport. On PC the PIP client's view follows the main one.
void RB_PIP_ClearViewportZ(float depth, int clientIndex)
{
	float clearColor[4];
	sub_140208E80(clearColor, clientIndex);
	RB_ClearShaderConstantState();
	R_SetRenderTargetSize(&gfxCmdBufSourceState, 2);  // R_RENDERTARGET_SCENE
	R_SetRenderTarget(gfxCmdBufContext, 2);
	const GfxBackEndData *data = data_14418F0F8;
	unsigned int index = data->viewInfoIndex + (data->isPIPClientView != 0);
	R_ClearScreen(gfxCmdBufState.prim.device, 2, clearColor, depth, 0, &data->viewInfo[index].displayViewport);
}

static void RB_BeginDisplayView(const GfxViewInfo *viewInfo)
{
	R_SetRenderTargetSize(&gfxCmdBufSourceState, 1);  // R_RENDERTARGET_FRAME_BUFFER
	R_SetRenderTarget(gfxCmdBufContext, 1);
	R_BeginView(&gfxCmdBufSourceState, viewInfo->sceneDef, viewInfo->viewParms);
	R_SetViewportStruct(&gfxCmdBufSourceState, &viewInfo->displayViewport);
}

// Store 1401B03F0  gfx_d3d/rb_draw3d.cpp:756
void RB_ExecDisplayCmds(const GfxViewInfo *viewInfo)
{
	if (!viewInfo->displayCmds)
		return;
	R_InitCmdBufSourceState(&gfxCmdBufSourceState, gfxCmdBufInput, 0);
	gfxCmdBufSourceState.data = data_14418F0F8;
	RB_ClearShaderConstantState();
	RB_BeginDisplayView(viewInfo);
	RB_ExecuteRenderCommandsLoop(viewInfo->displayCmds);
}

// RB_PaintWindowsToMainScreen (gfx_d3d/rb_draw3d.cpp:2785) is inlined on PC. Draw the picture in picture
// first and exclude its rectangle from the main view's post effects. Restore the display viewport before 2D.
static void RB_PaintWindowsToMainScreen(const GfxBackEndData *data)
{
	GfxViewport *cutBoxes[4];
	int count = 0;
	for (unsigned int i = 1; i < data->pipInfoCount + 1; ++i)
	{
		GfxViewInfo *view = &data->viewInfo[i];
		view->input.data = data;
		if (view->renderTargetId == 2)
		{
			cutBoxes[count++] = &view->displayViewport;
			RB_DoResampleAndPostEffects(view, false);
			RB_ExecDisplayCmds(view);
		}
	}
	for (unsigned int i = 0; i < data->viewInfoCount; ++i)
	{
		GfxViewInfo *view = &data->viewInfo[i];
		view->input.data = data;
		if (view->renderTargetId != 2)
			continue;
		if (count)
		{
			GfxViewport saved = view->displayViewport;
			if (saved.width < view->sceneViewport.width)
				view->displayViewport.width = view->sceneViewport.width;
			if (saved.height < view->sceneViewport.height)
				view->displayViewport.height = view->sceneViewport.height;
			RB_DoResampleAndPostEffectsWithCutBox(view, cutBoxes, count);
			view->displayViewport = saved;
		}
		else
			RB_DoResampleAndPostEffects(view, true);
		RB_ExecDisplayCmds(view);
	}
}

static void RB_SetupDisplay2D(const GfxViewInfo *viewInfo)
{
	R_InitCmdBufSourceState(&gfxCmdBufSourceState, &viewInfo->input, 0);
	RB_BeginDisplayView(viewInfo);
	R_Set2D(&gfxCmdBufSourceState);
	RB_ClearShaderConstantState();
}

// Store 1401B0B90  gfx_d3d/rb_draw3d.cpp:2886
void RB_StandardDrawCommandsCommon()
{
	const GfxBackEndData *data = data_14418F0F8;
	if (!data->viewInfoCount && !data->pipInfoCount)
		return;
	RB_PaintWindowsToMainScreen(data);
	if (data->viewInfoCount)
		RB_SetupDisplay2D(&data->viewInfo[0]);
	if (data->pipInfoCount)
		RB_SetupDisplay2D(&data->viewInfo[1]);
}

// Store 1401B03D0  gfx_d3d/rb_draw3d.cpp:3087
void RB_Draw3DCommon()
{
	RB_StandardDrawCommandsCommon();
}

// Store 1401B03E0  gfx_d3d/rb_draw3d.cpp:3057
void RB_Draw3DInternal(const GfxViewInfo *viewInfo)
{
	RB_StandardDrawCommands((GfxViewInfo *)viewInfo);
}
