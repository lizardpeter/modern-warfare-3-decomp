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

// Store 1401BA2E0  gfx_d3d/rb_tess.cpp (PC: R_DrawXModelSkinnedUncached)
// Through the dynamic buffers: the surface's triangles and its skinned vertices, from the buffer's start again when
// they don't fit what's left.
void R_DrawXModelSkinnedUncached(const GfxCmdBufContext *context, const XSurface *xsurf, const void *skinnedVert)
{
	GfxCmdBufState *state = context->state;
	GfxDrawPrimArgs args;
	args.triCount = XSurfaceGetNumTris(xsurf);
	args.vertexCount = XSurfaceGetNumVerts(xsurf);
	args.baseIndex = R_SetIndexData(&state->prim, xsurf->triIndices, args.triCount);
	if (data_14419D1A8->used + args.vertexCount * 0x20 > data_14419D1A8->total)
		data_14419D1A8->used = 0;
	int offset = R_SetVertexData(state, skinnedVert, args.vertexCount, 0x20);
	R_SetStreamSource(&state->prim, (IDirect3DVertexBuffer9 *)data_14419D1A8->buffer, offset, 0x20);
	R_DrawIndexedPrimitive(&state->prim, &args);
}
