// gfx_d3d/r_draw_staticmodel.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_draw_staticmodel.h"
#include "database/db_registry.h"
#include "gfx_d3d/rb_backend.h"
#include "universal/com_math.h"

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

// A model surface's draw arguments, with its zone's index buffer set (R_SetupStaticModelPrim, r_draw_staticmodel.cpp:287).
static inline void R_SetupStaticModelPrim(GfxCmdBufState *state, const XSurface *surf, GfxDrawPrimArgs *args)
{
	args->vertexCount = surf->vertCount;
	args->triCount = surf->triCount;
	IDirect3DIndexBuffer9 *ib;
	DB_GetIndexBufferAndBase(surf->zoneHandle, surf->triIndices, &ib, &args->baseIndex);
	R_SetIndexBuffer(&state->prim, ib);
}

static inline void R_SetStaticModelVertexBuffer(GfxCmdBufState *state, const XSurface *surf)
{
	unsigned int stride = XSurfaceGetVert0Size(surf);
	IDirect3DVertexBuffer9 *vb;
	int offset;
	DB_GetVertexBufferAndOffset(surf->zoneHandle, (int)(long long)surf->verts0, &vb, &offset);
	R_SetStreamSource(&state->prim, vb, offset, stride);
}

// Store 1401D5190  gfx_d3d/r_draw_staticmodel.cpp (R_DrawStaticModelArray_NonOptimized, r_draw_staticmodel.cpp:2078,
// and the surface walk its caller does in the reference)
// Draws static models one at a time, each surface with every model of its list: placement and lighting, the pass's
// per-prim arguments, the draw.
void sub_1401D5190(GfxStaticModelDrawStream *drawStream, const GfxCmdBufContext *context)
{
	GfxCmdBufSourceState *source = context->source;
	GfxCmdBufState *state = context->state;
	int surfCount = (drawStream->smodelSurfHeader[1] >> 12) + 1;
	do
	{
		unsigned int packed = *drawStream->smodelSurfIter->current++;
		const GfxStaticModelList *list = (const GfxStaticModelList *)(drawStream->lists + (packed >> 4) * 4);
		const XSurface *surf = &list->surfs[packed & 0xF];
		drawStream->smodelCount = list->count;
		drawStream->smodelList = list->smodels;
		drawStream->localSurf = surf;
		GfxDrawPrimArgs args;
		R_SetupStaticModelPrim(state, surf, &args);
		R_SetStaticModelVertexBuffer(state, surf);
		unsigned int smodelCount = drawStream->smodelCount;
		const unsigned short *smodelList = drawStream->smodelList;
		const GfxStaticModelDrawInst *drawInsts = data_144431BB0->smodelDrawInsts;
		unsigned int i = 0;
		do
		{
			const GfxStaticModelDrawInst *drawInst = &drawInsts[smodelList[i]];
			R_DrawStaticModel_SetPlacement(drawInst, source);
			if (drawInst->lightingHandle != 1)
				R_SetModelLightingCoordsForSource(drawInst->lightingHandle, source);
			sub_1401EA350(&drawInst->groundLighting, source);
			R_SetupPassPerPrimArgs(*context);
			R_DrawIndexedPrimitive(&state->prim, &args);
		} while (++i < smodelCount);
	} while (--surfCount);
}

// Store 1401D5BC0  gfx_d3d/r_draw_staticmodel.cpp (the same without lighting, for the depth passes)
void sub_1401D5BC0(GfxSModelSurfIter *iter, const GfxCmdBufContext *context)
{
	GfxCmdBufSourceState *source = context->source;
	GfxCmdBufState *state = context->state;
	const char *lists = iter->lists;
	int surfCount = (iter->current[1] >> 12) + 1;
	iter->current += 2;
	do
	{
		unsigned int packed = *iter->current++;
		const GfxStaticModelList *list = (const GfxStaticModelList *)(lists + (packed >> 4) * 4);
		unsigned int smodelCount = list->count;
		const XSurface *surf = &list->surfs[packed & 0xF];
		GfxDrawPrimArgs args;
		R_SetupStaticModelPrim(state, surf, &args);
		R_SetStaticModelVertexBuffer(state, surf);
		const GfxStaticModelDrawInst *drawInsts = data_144431BB0->smodelDrawInsts;
		unsigned int i = 0;
		do
		{
			R_DrawStaticModel_SetPlacement(&drawInsts[list->smodels[i]], source);
			R_SetupPassPerPrimArgs(*context);
			R_DrawIndexedPrimitive(&state->prim, &args);
		} while (++i < smodelCount);
	} while (--surfCount);
}

// Store 1401D5E90  gfx_d3d/r_draw_staticmodel.cpp (PC only)
// Draws static models whose vertices are already placed in the world (the static model cache) from the frame's
// pre-tessellated indices: one draw for all of a surface's models.
void sub_1401D5E90(GfxSModelSurfIter *iter, unsigned int header, const GfxCmdBufContext *context)
{
	R_SetupPassPerPrimArgs(*context);
	GfxCmdBufState *state = context->state;
	R_SetIndexBuffer(&state->prim, context->source->data->preTessIb);
	int surfCount = (header >> 28) + 1;
	do
	{
		unsigned int packed = *iter->current++;
		const GfxPreTessModelList *list = (const GfxPreTessModelList *)(iter->lists + (packed >> 4) * 4);
		const XSurface *surf = &list->surfs[packed & 0xF];
		GfxDrawPrimArgs args;
		args.vertexCount = 0x10000;
		args.triCount = surf->triCount * list->count;
		args.baseIndex = surf->baseTriIndex * list->count * 3 + list->baseIndex;
		// The cache's vertices are in blocks of 0x1000 32-vertex segments, which 16-bit indices reach.
		unsigned int offset = ((unsigned short)(list->cachedIndex - 1) & 0xFFFFF000) << 9;
		R_SetStreamSourceInline(&state->prim, data_14419D0F0, offset, 0x20);
		R_DrawIndexedPrimitive(&state->prim, &args);
	} while (--surfCount);
}

// Store 1401D5DF0  gfx_d3d/r_draw_staticmodel.cpp:2058
// The world matrix of a static model, relative to the eye.
void R_DrawStaticModel_SetPlacement(const GfxStaticModelDrawInst *drawInst, GfxCmdBufSourceState *source)
{
	float scale = drawInst->scale;
	float axis[3][3];
	__builtin_memcpy(axis, drawInst->axis, sizeof(axis));
	float(*world)[4] = R_GetActiveWorldMatrix(source);
	float origin[3];
	origin[0] = drawInst->origin[0] - source->eyeOffset[0];
	origin[1] = drawInst->origin[1] - source->eyeOffset[1];
	origin[2] = drawInst->origin[2] - source->eyeOffset[2];
	MatrixSet44(world, origin, axis, scale);
}
