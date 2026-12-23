// gfx_d3d/r_draw_sunshadow.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/rb_shadow.h"
#include "gfx_d3d/rb_backend.h"
#include "qcommon/dvar.h"

// Store 1401D6120  gfx_d3d/r_draw_sunshadow.cpp:37 (the PC version)
// Draws one partition of the sun's shadow map: the first partition clears the whole target; each is drawn inside its
// own scissor rectangle, a partition's height further down, with the sun's depth bias.
void R_DrawSunShadowMapCallback(const void *userData, GfxCmdBufContext context)
{
	const GfxDrawSunShadowMapData *data = (const GfxDrawSunShadowMapData *)userData;
	int partitionIndex = data->partitionIndex;
	R_SetRenderTarget(context, data->renderTargetId);
	IDirect3DDevice9 *device = context.state->prim.device;
	if (!partitionIndex)
		R_ClearScreen(device, 3, shadowmapClearColor, 1.0f, 0, nullptr);  // D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER
	GfxViewport scissor = data->partition->viewport;
	scissor.y += data->shadowmapSize * partitionIndex;
	R_HW_EnableScissor(context, &scissor);
	R_SetShadowmapPolygonOffset(device, sm_sunPolygonOffsetScale->current.value, sm_sunPolygonOffsetBias->current.value);
	R_DrawSurfs_Unsorted(context, data->drawList);
	R_HW_DisableScissor(context.state);
}
