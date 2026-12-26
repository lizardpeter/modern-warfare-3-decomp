// gfx_d3d/rb_draw3d.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/rb_draw3d.h"
#include "gfx_d3d/r_buffers.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_model_lighting.h"
#include "qcommon/dvar.h"

#include <string.h>

// Binds a render target with no shader constants taken as set (the PC version's start of a pass).
static inline void R_SetSceneTarget(int renderTargetId)
{
	memset(gfxCmdBufState.vertexShaderConstState, 0,
		sizeof(gfxCmdBufState.vertexShaderConstState) + sizeof(gfxCmdBufState.pixelShaderConstState));
	R_SetRenderTargetSize(&gfxCmdBufSourceState, renderTargetId);
	R_SetRenderTarget(gfxCmdBufContext, renderTargetId);
}

// Store 1401B05D0  gfx_d3d/rb_draw3d.cpp:1606 (the PC version)
// Draws a view of the scene, in order: the static model cache's new vertices, the shadow maps, the model lighting's
// changes, the scene's depth into the float depth target (needsFloatZ), the clear (all of the target, or depth and the
// viewport for a picture in picture view, whose place the main view gives a near depth so nothing draws behind it), the opaque
// surfaces, a depth prepass by r_depthPrepass (not when the float depth pass left the same depth), decals and
// transparent surfaces, ambient occlusion, the occlusion queries and the sun, then, with the front end's effects in,
// the emissive surfaces (over a copy of the scene when they distort it) and the sun's glare. It ends with the event
// query the front end waits for before it writes into this frame's buffers again.
void RB_StandardDrawCommands(GfxViewInfo *viewInfo)
{
	const GfxBackEndData *data = data_14418F0F8;
	if (data->smodelCacheCount)
	{
		IDirect3DVertexBuffer9 *vb = data_14419D0F0;
		unsigned int firstVert = 0;
		for (unsigned int i = 0; i < data_14418F0F8->smodelCacheCount; ++i)
		{
			const GfxCachedSModel *cached = sub_140202C30(data_14418F0F8->smodelCacheIndex[i]);
			unsigned int vertCount = data_140499AB0[cached->allocLevel];
			void *verts = R_LockIndexBuffer(vb, cached->baseVertIndex * 0x20, vertCount * 0x20, 0x1000);  // D3DLOCK_NOOVERWRITE
			Com_Memcpy(verts, data_14418F0F8->smodelVerts[firstVert], vertCount * 0x20);
			R_UnlockIndexBuffer(vb);
			firstVert += vertCount;
		}
	}
	sub_1401B2630(data->unknown4193C);
	if (viewInfo->dynamicShadowType == 1)
	{
		if (R_AnySunHasShadowMap(data))
			RB_SunShadowMaps(data, viewInfo);
		if (data->spotShadowCount)
			RB_SpotShadowMaps(data, viewInfo);
	}
	R_ProcessWorkerCmdsWithTimeout(RB_IsOpaqueReady, 1);
	RB_PatchModelLighting((const GfxModelLightingPatch *)data->modelLightingPatchList, data->modelLightingPatchCount);

	GfxCmdBuf cmdBuf;
	bool depthPrepass = r_depthPrepass->current.integer != 0;
	R_InitContext(data, &cmdBuf);
	if (viewInfo->needsFloatZ)
	{
		R_SetSceneTarget(5);  // R_RENDERTARGET_FLOAT_Z
		R_ClearScreen(gfxCmdBufState.prim.device, 6, colorWhite, 1.0f, 0, nullptr);  // ZBUFFER | STENCIL
		R_InitContext(data, &cmdBuf);
		sub_1401B01D0(5, viewInfo, &cmdBuf, true);
		if (dx.multiSampleType == 0)
			depthPrepass = false;
	}
	if (viewInfo->isPIPScene)
	{
		RB_PIP_ClearViewportZ(1.0f, viewInfo->clientIndex);
	}
	else
	{
		int clientIndex = viewInfo->clientIndex;
		R_SetSceneTarget(viewInfo->renderTargetId);  // R_SetAndClearSceneTarget
		IDirect3DDevice9 *device = gfxCmdBufState.prim.device;
		float clearColor[4];
		sub_140208E80(clearColor, clientIndex);
		R_ClearScreen(device, 7, clearColor, 1.0f, 0, nullptr);  // TARGET | ZBUFFER | STENCIL
		if (data->isPIPClientView)
			RB_PIP_ClearViewportZ(0.015625f, viewInfo->clientIndex);
	}
	R_InitContext(data, &cmdBuf);
	sub_1401D3D80(viewInfo, &viewInfo->drawList[2], &cmdBuf);
	if (depthPrepass)
	{
		R_InitContext(data, &cmdBuf);
		sub_1401B01D0(viewInfo->renderTargetId, viewInfo, &cmdBuf, r_depthPrepass->current.integer == 2);
	}
	R_InitContext(data, &cmdBuf);
	sub_1401D3F40(viewInfo, &viewInfo->drawList[0], &cmdBuf, 0);
	R_InitContext(data, &cmdBuf);
	sub_1401D3FE0(viewInfo, &viewInfo->drawList[1], &cmdBuf);
	if (sub_1401B9810(viewInfo))
	{
		if (sub_1401B9800(viewInfo))
			sub_1401B8F90(viewInfo);
		else
			sub_1401B9020(viewInfo);
	}
	RB_StandardDrawCommands_PreDrawOcclusionQueriesAndSun(viewInfo);
	RB_DrawOcclusionQueries(data_14418F0F8->viewInfoIndex);
	RB_StandardDrawCommands_PreDrawOcclusionQueriesAndSun(viewInfo);
	RB_DrawSun(data_14418F0F8->viewInfoIndex);
	R_ProcessWorkerCmdsWithTimeout(RB_IsEmissiveReady, 1);
	if (viewInfo->needsDistortionResolve)
	{
		R_SetRenderTargetSize(&gfxCmdBufSourceState, viewInfo->renderTargetId);
		R_SetRenderTarget(gfxCmdBufContext, viewInfo->renderTargetId);
		sub_1401B0120(gfxCmdBufContext, gfxRenderTargets[3].image);  // R_RENDERTARGET_RESOLVED_POST_SUN
	}
	R_InitContext(data, &cmdBuf);
	R_DrawEmissive(viewInfo, &viewInfo->drawList[5], &cmdBuf);
	RB_StandardDrawCommands_PreDrawOcclusionQueriesAndSun(viewInfo);
	RB_DrawSunPostEffects(data_14418F0F8->viewInfoIndex);

	((GfxBackEndData *)data)->endFence = data_144435AF8[(unsigned int)data_144435BF8];
	data_144435BF8 = (data_144435BF8 + 1) & 31;
	data->endFence->lpVtbl->Issue(data->endFence, 1);  // D3DISSUE_END
	R_ProcessWorkerCmdsWithTimeout(RB_IsFinishReady, 1);
	if (!data->finishReady)
		return;
	if (developer->current.integer)  // RB_EndSceneDebug: the state its drawing needs; the drawing is compiled out
	{
		GfxCmdBufContext context = gfxCmdBufContext;
		R_InitCmdBufSourceState(context.source, &viewInfo->input, 0);
		memcpy(context.state, &gfxCmdBufState, sizeof(gfxCmdBufState));
		memset(context.state->vertexShaderConstState, 0, sizeof(context.state->vertexShaderConstState));
		memset(context.state->pixelShaderConstState, 0, sizeof(context.state->pixelShaderConstState));
		R_SetRenderTargetSize(&gfxCmdBufSourceState, viewInfo->renderTargetId);
		R_BeginView(&gfxCmdBufSourceState, viewInfo->sceneDef, viewInfo->viewParms);
		R_SetViewportStruct(&gfxCmdBufSourceState, &viewInfo->sceneViewport);
		R_SetRenderTarget(gfxCmdBufContext, viewInfo->renderTargetId);
		R_Set3D(&gfxCmdBufSourceState);
		memcpy(&gfxCmdBufState, context.state, sizeof(gfxCmdBufState));
	}
	viewInfo->sceneResolveRenderTargetId = 2;  // R_RENDERTARGET_SCENE
}
