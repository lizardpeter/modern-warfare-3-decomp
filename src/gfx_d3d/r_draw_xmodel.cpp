// gfx_d3d/r_draw_xmodel.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_draw_xmodel.h"
#include "database/db_registry.h"
#include "gfx_d3d/rb_backend.h"

// Store 1401BA1F0  gfx_d3d/rb_tess.cpp:1279 (the PC version)
// Draws a skinned model surface from the frame's skinned vertex cache, or from memory when it isn't there.
void R_DrawXModelSkinnedModelSurf(const GfxCmdBufContext *context, const GfxModelSkinnedSurface *modelSurf)
{
	GfxCmdBufContext local = *context;
	int offset = modelSurf->skinnedCachedOffset;
	if (offset < 0)
	{
		R_DrawXModelSkinnedUncached(&local, modelSurf->xsurf, modelSurf->skinnedVert);
		return;
	}
	const XSurface *xsurf = modelSurf->xsurf;
	GfxDrawPrimArgs args;
	args.vertexCount = xsurf->vertCount;
	args.triCount = xsurf->triCount;
	IDirect3DIndexBuffer9 *ib;
	DB_GetIndexBufferAndBase(xsurf->zoneHandle, xsurf->triIndices, &ib, &args.baseIndex);
	GfxCmdBufPrimState *prim = &local.state->prim;
	R_SetIndexBuffer(prim, ib);
	R_SetStreamSource(prim, (IDirect3DVertexBuffer9 *)local.source->data->skinnedCacheVb->buffer, offset, 0x20);
	R_DrawIndexedPrimitive(prim, &args);
}
