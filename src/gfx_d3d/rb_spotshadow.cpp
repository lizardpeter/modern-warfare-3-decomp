// gfx_d3d/rb_spotshadow.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/rb_shadow.h"
#include "gfx_d3d/rb_backend.h"
#include "qcommon/dvar.h"

// Store 1401B8C70  gfx_d3d/rb_spotshadow.cpp:39 (the PC version)
// Draws one spot light's shadow map: clears the target if this shadow is the first in it, sets the depth bias from
// the target's dvars and, where shadow maps are colour targets, clears this shadow's part by drawing over it.
void R_DrawSpotShadowMapCallback(const void *userData, GfxCmdBufContext context)
{
	const GfxDrawSpotShadowMapData *data = (const GfxDrawSpotShadowMapData *)userData;
	const GfxSpotShadow *spotShadow = data->spotShadow;
	const GfxDrawList *drawList = data->drawList;
	R_SetRenderTarget(context, spotShadow->renderTargetId);
	IDirect3DDevice9 *device = context.state->prim.device;
	if (spotShadow->clearScreen)
		R_ClearScreen(device, 3, shadowmapClearColor, 1.0f, 0, nullptr);  // D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER
	if (spotShadow->renderTargetId == 10)
		R_SetShadowmapPolygonOffset(device, data_14442EF08->current.value, data_14442EF00->current.value);
	else
		R_SetShadowmapPolygonOffset(device, sm_spotPolygonOffsetScale->current.value,
			sm_spotPolygonOffsetBias->current.value);
	if (!data_14442F424)
		R_DrawQuadMesh(context, data_144431B08, spotShadow->clearMesh);
	R_DrawSurfs_Unsorted(context, drawList);
}
