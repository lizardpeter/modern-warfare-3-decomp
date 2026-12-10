// gfx_d3d/r_draw_staticmodel.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_draw_staticmodel.h"
#include "database/db_registry.h"

// Store 1401D6FE0  gfx_d3d/r_draw_staticmodel.cpp (PC: R_SetStaticModelVertexBuffer, r_draw_staticmodel.cpp:255,
// without its vertex declaration update, and with the index buffer R_SetupStaticModelPrim sets)
// A static model surface's buffers: its zone's index buffer, and its zone's vertex buffer from the surface's vertices
// on stream 0 (nothing on stream 1).
void sub_1401D6FE0(GfxCmdBufState *state, const XSurface *surf)
{
	IDirect3DIndexBuffer9 *ib = DB_GetIndexBuffer(surf->zoneHandle);
	if (state->prim.indexBuffer != ib)
	{
		state->prim.indexBuffer = ib;
		state->prim.device->lpVtbl->SetIndices(state->prim.device, ib);
	}
	unsigned int stride = XSurfaceGetVert0Size(surf);
	IDirect3DVertexBuffer9 *vb;
	int offset;
	DB_GetVertexBufferAndOffset(surf->zoneHandle, (int)(long long)surf->verts0, &vb, &offset);
	R_SetStreamSourceInline(&state->prim, vb, offset, stride);
}
