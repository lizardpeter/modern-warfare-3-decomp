// gfx_d3d/rb_tess.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/rb_tess.h"
#include "gfx_d3d/rb_backend.h"

// Draws from the world's origin, unscaled (R_SetObjectIdentityPlacement, rb_tess.cpp:221, without the depth hack).
static inline void R_SetIdentityPlacement(GfxCmdBufSourceState *source)
{
	if (source->objectPlacement[0] != &data_14418F140)
	{
		source->objectPlacement[0] = &data_14418F140;
		R_ChangeObjectScaledPlacementRemote(source, &data_14418F140);
	}
}

// The pass's vertex declaration for a vertex type, and the depth range of the view: the scene's for a camera view,
// otherwise -1, which R_ChangeDepthRange takes as the view model's.
static inline void R_SetVertexDeclAndDepthRange(GfxCmdBufContext context, int vertDeclType)
{
	context.state->prim.vertDeclType = vertDeclType;
	R_UpdateVertexDecl(context.state);
	int depthRangeType = context.source->cameraView ? 0 : -1;
	if (depthRangeType != context.state->depthRangeType)
		R_ChangeDepthRange(context.state, depthRangeType);
}

// Store 1401BB370  gfx_d3d/rb_tess.cpp:373
// Draws a material's spark effects: each one's part of the frame's spark mesh, with the shared spark indices and its
// cloud's constants.
void R_TessSparkSurfList(const GfxDrawListArgs *args, GfxSparkSurfIter *iter)
{
	GfxCmdBufContext context = args->context;
	GfxCmdBufSourceState *source = context.source;
	GfxCmdBufState *state = context.state;
	R_SetupPassCriticalPixelShaderArgs(context);
	R_SetIdentityPlacement(source);
	R_ChangeDepthHackNearClip(source, 0);
	R_SetVertexDeclAndDepthRange(context, VERTDECL_POS_TEX);
	const GfxBackEndData *data = source->data;
	GfxSparkSurf sparkSurf = *iter->current;
	unsigned short materialSortedIndex = sparkSurf.materialSortedIndex;
	do
	{
		const FxSparkMeshData *sparkData = &data->sparkData[sparkSurf.sparkDataIndex];
		R_SetIndexBuffer(&state->prim, particleCloudSparkIndexBuffer);
		unsigned int vertSize = data->mesh[4].vertSize;
		R_SetStreamSourceInline(&state->prim, data->mesh[4].vbBuffer, sparkData->baseVertex * vertSize, vertSize);
		R_SetParticleCloudConstants(source, &sparkData->cloud, 0);
		R_SetupPassPerObjectArgs(context);
		R_SetupPassPerPrimArgs(context);
		GfxDrawPrimArgs drawArgs;
		drawArgs.vertexCount = 0x9000 - sparkData->baseVertex;  // what is left of the mesh
		drawArgs.triCount = sparkData->triCount;
		drawArgs.baseIndex = 0;
		R_DrawIndexedPrimitive(&state->prim, &drawArgs);
		if (++iter->current == iter->end)
			return;
		sparkSurf = *iter->current;
	} while (sparkSurf.materialSortedIndex == materialSortedIndex);
}

// Store 1401BAFE0  gfx_d3d/rb_tess.cpp:969
// Draws one particle cloud: 0x400 particles, or that halved up to three times, of 4 vertices and 2 triangles, or for a
// spark cloud, whose shape comes from three clouds, of 8 and 6.
void R_TessParticleCloudList(const GfxDrawListArgs *args, GfxCloudSurfIter *iter)
{
	GfxCmdBufContext context = args->context;
	GfxCmdBufSourceState *source = context.source;
	GfxCmdBufState *state = context.state;
	unsigned int cloudDataIndex = iter->current->cloudDataIndex;
	++iter->current;
	const GfxParticleCloud *cloud = &source->data->cloudData[cloudDataIndex];
	R_SetParticleCloudConstants(source, cloud, 0);
	if (cloud->flags & 4)
	{
		R_SetParticleCloudConstants(source, cloud + 1, 1);
		R_SetParticleCloudConstants(source, cloud + 2, 2);
	}
	R_SetupPassCriticalPixelShaderArgs(context);
	R_ChangeDepthHackNearClip(source, 0);
	R_SetVertexDeclAndDepthRange(context, VERTDECL_POS_TEX);
	int vertexCount;
	int triCount;
	if (cloud->flags & 4)
	{
		R_SetIndexBuffer(&state->prim, particleCloudSparkIndexBuffer);
		R_SetStreamSource(&state->prim, particleCloudSparkVertexBuffer, 0, 0x14);
		vertexCount = 8;
		triCount = 6;
	}
	else
	{
		R_SetIndexBuffer(&state->prim, particleCloudIndexBuffer);
		R_SetStreamSource(&state->prim, particleCloudVertexBuffer, 0, 0x14);
		vertexCount = 4;
		triCount = 2;
	}
	if (source->objectPlacement[0] != &cloud->placement)
	{
		source->objectPlacement[0] = &cloud->placement;
		R_ChangeObjectScaledPlacementRemote(source, &cloud->placement);
	}
	if (cloud->flags & 4)
	{
		if (source->objectPlacement[1] != &cloud[1].placement)
		{
			source->objectPlacement[1] = &cloud[1].placement;
			R_ChangeObjectPlacementAlternate(source, &cloud[1].placement, 1);
		}
		if (source->objectPlacement[2] != &cloud[2].placement)
		{
			source->objectPlacement[2] = &cloud[2].placement;
			R_ChangeObjectPlacementAlternate(source, &cloud[2].placement, 2);
		}
	}
	R_SetupPassPerObjectArgs(context);
	R_SetupPassPerPrimArgs(context);
	int particleCount = 0x400 >> (cloud->flags & 3);
	GfxDrawPrimArgs drawArgs;
	drawArgs.vertexCount = particleCount * vertexCount;
	drawArgs.triCount = particleCount * triCount;
	drawArgs.baseIndex = 0;
	R_DrawIndexedPrimitive(&state->prim, &drawArgs);
}

// Store 1401BB220  gfx_d3d/rb_tess.cpp (PC only; R_TessTrianglesList, rb_tess.cpp:2969, with the frame's
// pre-tessellated index buffer)
// Draws pre-tessellated world surfaces, lit or not. A technique whose flag 0x20 is set takes the vertex declaration
// its technique set's world vertices have; the others only read the plain world vertex.
void R_TessTrianglesPreTessList(const GfxDrawListArgs *args, GfxBspPreTessSurfIter *iter)
{
	GfxCmdBufContext context = args->context;
	GfxCmdBufSourceState *source = context.source;
	GfxCmdBufState *state = context.state;
	R_SetupPassCriticalPixelShaderArgs(context);
	int baseTechType = args->baseTechType;
	R_SetIdentityPlacement(source);
	R_ChangeDepthHackNearClip(source, 0);
	int vertDeclType = VERTDECL_WORLD;
	if (state->technique->flags & 0x20)
		vertDeclType = state->material->techniqueSet->worldVertFormat + VERTDECL_WORLD;
	R_SetVertexDeclAndDepthRange(context, vertDeclType);
	R_SetIndexBuffer(&state->prim, source->data->preTessIb);
	R_SetupPassPerObjectArgs(context);
	R_SetupPassPerPrimArgs(context);
	if (baseTechType == 9)  // TECHNIQUE_LIT
		R_DrawBspDrawSurfsLitPreTess(iter, context);
	else
		R_DrawBspDrawSurfsPreTess(iter, context, baseTechType);
}
