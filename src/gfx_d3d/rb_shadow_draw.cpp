// The PC shadow passes share the same draw-call path and use a separate source state per shadow.
#include "gfx_d3d/rb_draw3d.h"

#include <string.h>

// 827228A8  gfx_d3d/r_cmdbuf.cpp:211  Store 1401C4F80
void R_InitContext(const GfxBackEndData *data, GfxCmdBuf *cmdBuf)
{
	(void)data;
	cmdBuf->device = (IDirect3DDevice9 *)dx.device;
}

// 8277EE08  gfx_d3d/r_state.cpp:1699  Store 140201200
void R_SetViewportStruct(GfxCmdBufSourceState *source, const GfxViewport *viewport)
{
	source->viewMode = 0;
	source->viewportIsDirty = true;
	source->sceneViewport = *viewport;
}

// 8277EEE8  gfx_d3d/r_state.cpp:1713  Store 140201220
void R_SetViewportValues(GfxCmdBufSourceState *source, int x, int y, int width, int height)
{
	GfxViewport viewport = {x, y, width, height};
	R_SetViewportStruct(source, &viewport);
}

// 82780C20  gfx_d3d/r_state.cpp:2142  Store 1401FF280
// The callback gets a private copy of the current device state. Invalidate the cached shader
// constants on entry and retain all state changes the callback makes when it returns.
void R_DrawCall(GfxDrawCallback callback, const void *userData, GfxCmdBufSourceState *source,
	const void *sceneDef, const GfxViewParms *viewParms, GfxCmdBuf *cmdBuf)
{
	(void)cmdBuf;
	R_BeginView(source, sceneDef, viewParms);
	GfxCmdBufState state;
	memcpy(&state, &gfxCmdBufState, sizeof(state));
	memset(state.vertexShaderConstState, 0, sizeof(state.vertexShaderConstState) + sizeof(state.pixelShaderConstState));
	GfxCmdBufContext context = {source, &state};
	callback(userData, context);
	memcpy(&gfxCmdBufState, &state, sizeof(state));
}

// 82737D00  gfx_d3d/r_draw_sunshadow.cpp:162  Store 1401D6020
void R_DrawSunShadowMap(const GfxViewInfo *viewInfo, const GfxDrawList *drawList, unsigned int partitionIndex,
	GfxCmdBuf *cmdBuf)
{
	GfxCmdBufSourceState source;
	R_InitCmdBufSourceState(&source, &viewInfo->input, 0);
	int size = viewInfo->sunShadowmapSize;
	int target = viewInfo->sunShadowRenderTargetId;
	R_SetRenderTargetSize(&source, target);
	const GfxSunShadowPartition *partition = &viewInfo->input.data->sunShadowPartitions[partitionIndex];
	R_SetViewportValues(&source, 0, size * partitionIndex, size, size);
	GfxDrawSunShadowMapData data = {(int)partitionIndex, partition, drawList, size, target};
	R_DrawCall(R_DrawSunShadowMapCallback, &data, &source, viewInfo->sceneDef, &partition->viewParms, cmdBuf);
}

// 827ACC08  gfx_d3d/rb_sunshadow.cpp:27  Store 1401B9A80
void RB_SunShadowMaps(const GfxBackEndData *data, const GfxViewInfo *viewInfo)
{
	for (unsigned int i = 0; i < 2; ++i)
	{
		GfxCmdBuf cmdBuf;
		R_InitContext(data, &cmdBuf);
		R_DrawSunShadowMap(viewInfo, &viewInfo->drawList[i + 3], i, &cmdBuf);
	}
}

// 827AC270  gfx_d3d/rb_spotshadow.cpp:153  Store 1401B8BA0
void R_DrawSpotShadowMap(const GfxViewInfo *viewInfo, const GfxDrawList *drawList, unsigned int spotIndex,
	GfxCmdBuf *cmdBuf)
{
	GfxCmdBufSourceState source;
	R_InitCmdBufSourceState(&source, &viewInfo->input, 0);
	const GfxSpotShadow *shadow = &viewInfo->input.data->spotShadows[spotIndex];
	R_SetRenderTargetSize(&source, shadow->renderTargetId);
	const GfxViewport &viewport = shadow->viewport;
	R_SetViewportValues(&source, viewport.x, viewport.y, viewport.width, viewport.height);
	GfxDrawSpotShadowMapData data = {shadow, drawList};
	R_DrawCall(R_DrawSpotShadowMapCallback, &data, &source, viewInfo->sceneDef, &shadow->viewParms, cmdBuf);
}

// 827AC378  gfx_d3d/rb_spotshadow.cpp:237  Store 1401B8AB0
// Draw each target's shadows together. Target 11 precedes target 10 regardless of list order.
void RB_SpotShadowMaps(const GfxBackEndData *data, const GfxViewInfo *viewInfo)
{
	for (int target = 11; target >= 10; --target)
	{
		for (unsigned int i = 0; i < data->spotShadowCount; ++i)
		{
			if (data->spotShadows[i].renderTargetId == target)
			{
				GfxCmdBuf cmdBuf;
				R_InitContext(data, &cmdBuf);
				R_DrawSpotShadowMap(viewInfo, &viewInfo->drawList[i + 6], i, &cmdBuf);
			}
		}
	}
}
