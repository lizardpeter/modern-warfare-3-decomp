// Vulkan's versions of the functions that draw the lists of surfaces (engine.h): the world (gfx_d3d/r_draw_bsp.cpp,
// rb_tess.cpp), static and skinned models (r_draw_staticmodel.cpp, r_draw_xmodel.cpp), sparks and particle clouds
// (rb_tess.cpp), and the shadow maps' callbacks (r_draw_sunshadow.cpp, rb_spotshadow.cpp).

#include "vk_setters.h"
#include "database/db_registry.h"
#include "gfx_d3d/r_draw_bsp.h"
#include "gfx_d3d/r_draw_staticmodel.h"
#include "gfx_d3d/r_draw_xmodel.h"
#include "gfx_d3d/rb_backend.h"
#include "gfx_d3d/rb_shadow.h"
#include "gfx_d3d/rb_tess.h"
#include "qcommon/dvar.h"

// ---- the world ---------------------------------------------------------------------------------------------------
// For R_SetStreamsForBspSurface (Store 1401D3B00). Layer data on stream 1 where the vertex type has some.
extern "C" void Vk_R_SetStreamsForBspSurface(GfxCmdBufPrimState *state, const srfTriangles_t *tris)
{
	unsigned int layerStride = g_layerDataStride[state->vertDeclType];
	unsigned int offset = tris->firstVertex * 0x2C;
	if (!layerStride)
		VkSetOneStream(state, g_worldDraw->worldVb, offset, 0x2C);
	else
	{
		VkSetStream(state, 0, g_worldDraw->worldVb, offset, 0x2C);
		VkSetStream(state, 1, g_worldDraw->layerVb, tris->vertexLayerData, layerStride);
	}
}

// Puts a texture on a sampler of the world's (1: reflection probe, 2: primary lightmap, 3: secondary lightmap) unless
// it is there already; a pass that doesn't use the sampler forgets what was.
static inline void R_SetBspTexture(unsigned int sampler, bool used,
	const GfxTexture *texture, const GfxTexture **current)
{
	if (!used)
	{
		*current = nullptr;
	}
	else if (*current != texture)
	{
		*current = texture;
		VkState_SetTexture(sampler, texture->basemap);
	}
}

// Draws what R_DrawTrianglesLit has gathered in the dynamic index buffer, if anything.
static inline void R_DrawGatheredTriangles(GfxCmdBufPrimState *primState, unsigned short vertexCount, int *triCount,
	int *baseIndex)
{
	if (!*triCount)
		return;
	GfxDrawPrimArgs args;
	args.vertexCount = vertexCount;
	args.triCount = *triCount;
	args.baseIndex = *baseIndex;
	VkDrawTriangles(primState, &args);
	*triCount = 0;
	*baseIndex = -1;
}

// For R_DrawTrianglesLit (Store 1401D3780). Runs of surfaces that share textures and vertices are gathered in
// the dynamic index buffer and drawn together. The vertex count is the largest surface's so far: it isn't reset between
// draws.
extern "C" void Vk_R_DrawTrianglesLit(GfxTrianglesDrawStream *drawStream, GfxCmdBufPrimState *primState)
{
	GfxBspSurfIter *iter = drawStream->bspSurfIter;
	const GfxTexture *reflectionProbeTexture = drawStream->reflectionProbeTexture;
	const GfxTexture *lightmapPrimaryTexture = drawStream->lightmapPrimaryTexture;
	const GfxTexture *lightmapSecondaryTexture = drawStream->lightmapSecondaryTexture;
	unsigned int customSamplerFlags = drawStream->customSamplerFlags;
	const GfxTexture *reflectionProbeTextures = g_worldDraw->reflectionProbeTextures;
	const GfxTexture *lightmapPrimaryTextures = g_worldDraw->lightmapPrimaryTextures;
	const GfxTexture *lightmapSecondaryTextures = g_worldDraw->lightmapSecondaryTextures;
	unsigned int laf = 0xFF20;  // lightmap 0x20, reflection probe 0xFF
	int firstVertex = -1;
	unsigned short vertexCount = 0;
	int gatheredTriCount = 0;
	int gatheredBaseIndex = -1;
	unsigned short header = *iter->current;
	do
	{
		++iter->current;
		unsigned int firstSurfIndex = *iter->current;
		++iter->current;
		const GfxSurface *surf = &data_144431BB0->surfaces[firstSurfIndex];
		if ((surf->laf ^ laf) & 0xFFFF)
		{
			R_DrawGatheredTriangles(primState, vertexCount, &gatheredTriCount, &gatheredBaseIndex);
			laf = surf->laf;
			unsigned int lightmapIndex = laf & 0xFF;
			R_SetBspTexture(1, customSamplerFlags & 1, &reflectionProbeTextures[laf >> 8 & 0xFF],
				&reflectionProbeTexture);
			R_SetBspTexture(3, customSamplerFlags & 4, &lightmapSecondaryTextures[lightmapIndex],
				&lightmapSecondaryTexture);
			R_SetBspTexture(2, customSamplerFlags & 2, &lightmapPrimaryTextures[lightmapIndex],
				&lightmapPrimaryTexture);
		}
		if (firstVertex != surf->tris.firstVertex)
		{
			R_DrawGatheredTriangles(primState, vertexCount, &gatheredTriCount, &gatheredBaseIndex);
			firstVertex = surf->tris.firstVertex;
			R_SetStreamsForBspSurface(primState, &surf->tris);
		}
		// The run's surfaces have consecutive indices: from the first one's to the last one's end.
		const GfxSurface *lastSurf = &data_144431BB0->surfaces[firstSurfIndex + (header & 0x7FFF)];
		unsigned short triCount =
			(unsigned short)((lastSurf->tris.baseIndex + lastSurf->tris.triCount * 3 - surf->tris.baseIndex) / 3);
		if (gatheredTriCount && sub_1401FBCE0(triCount))
			R_DrawGatheredTriangles(primState, vertexCount, &gatheredTriCount, &gatheredBaseIndex);
		int baseIndex = R_SetIndexData(primState, &data_144431BB0->indices[surf->tris.baseIndex], triCount);
		if (gatheredBaseIndex == -1)
			gatheredBaseIndex = baseIndex;
		gatheredTriCount += triCount;
		if (vertexCount < surf->tris.vertexCount)
			vertexCount = surf->tris.vertexCount;
		header = *iter->current;
	} while (!(header & 0x8000));
	R_DrawGatheredTriangles(primState, vertexCount, &gatheredTriCount, &gatheredBaseIndex);
	drawStream->reflectionProbeTexture = reflectionProbeTexture;
	drawStream->lightmapPrimaryTexture = lightmapPrimaryTexture;
	drawStream->lightmapSecondaryTexture = lightmapSecondaryTexture;
}

// For R_DrawBspDrawSurfsLitPreTess (Store 1401B9F10). One draw for each surface of a draw group.
extern "C" void Vk_R_DrawBspDrawSurfsLitPreTess(GfxBspPreTessSurfIter *iter, GfxCmdBufContext context)
{
	GfxCmdBufState *state = context.state;
	const GfxBspPreTessSurf *surf = iter->current;
	unsigned int customSamplerFlags = state->pass->customSamplerFlags;
	if (customSamplerFlags & 1)
		R_SetSamplerState(state, 1, 0x72);
	if (customSamplerFlags & 2)
		R_SetSamplerState(state, 2, 0x62);
	if (customSamplerFlags & 4)
		R_SetSamplerState(state, 3, 0x62);
	// The state's sampler entries hold the world's texture entries here (GfxTexture is GfxImage's first member).
	const GfxTexture *reflectionProbeTexture = (const GfxTexture *)state->samplerImage[1];
	const GfxTexture *lightmapPrimaryTexture = (const GfxTexture *)state->samplerImage[2];
	const GfxTexture *lightmapSecondaryTexture = (const GfxTexture *)state->samplerImage[3];
	const GfxTexture *reflectionProbeTextures = g_worldDraw->reflectionProbeTextures;
	const GfxTexture *lightmapPrimaryTextures = g_worldDraw->lightmapPrimaryTextures;
	const GfxTexture *lightmapSecondaryTextures = g_worldDraw->lightmapSecondaryTextures;
	unsigned int drawGroup = surf->drawGroup;
	unsigned int reflectionProbeIndex = 0xFF;
	unsigned int lightmapIndex = 0xFFFFFFFF;
	int firstVertex = -1;
	do
	{
		if (reflectionProbeIndex != surf->reflectionProbeIndex || lightmapIndex != surf->lightmapIndex)
		{
			reflectionProbeIndex = surf->reflectionProbeIndex;
			lightmapIndex = surf->lightmapIndex;
			R_SetBspTexture(1, customSamplerFlags & 1, &reflectionProbeTextures[reflectionProbeIndex],
				&reflectionProbeTexture);
			R_SetBspTexture(3, customSamplerFlags & 4, &lightmapSecondaryTextures[lightmapIndex],
				&lightmapSecondaryTexture);
			R_SetBspTexture(2, customSamplerFlags & 2, &lightmapPrimaryTextures[lightmapIndex],
				&lightmapPrimaryTexture);
		}
		if (firstVertex != surf->firstVertex)
		{
			firstVertex = surf->firstVertex;
			VkSetOneStream(&state->prim, surf->vb, firstVertex * 0x2C, 0x2C);
		}
		GfxDrawPrimArgs args;
		args.vertexCount = surf->vertexCount;
		args.triCount = surf->triCount;
		args.baseIndex = surf->baseIndex;
		VkDrawTriangles(&state->prim, &args);
		surf = ++iter->current;
	} while (surf != iter->end && drawGroup == surf->drawGroup);
	state->samplerImage[1] = (const GfxImage *)reflectionProbeTexture;
	state->samplerImage[3] = (const GfxImage *)lightmapSecondaryTexture;
	state->samplerImage[2] = (const GfxImage *)lightmapPrimaryTexture;
}

// ---- sparks, particle clouds, tessellated world surfaces -----------------------------------------------------------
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

// For R_TessSparkSurfList (Store 1401BB370).
extern "C" void Vk_R_TessSparkSurfList(const GfxDrawListArgs *args, GfxSparkSurfIter *iter)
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
		VkSetIndexBuffer(&state->prim, particleCloudSparkIndexBuffer);
		unsigned int vertSize = data->mesh[4].vertSize;
		VkSetOneStream(&state->prim, data->mesh[4].vbBuffer, sparkData->baseVertex * vertSize, vertSize);
		R_SetParticleCloudConstants(source, &sparkData->cloud, 0);
		R_SetupPassPerObjectArgs(context);
		R_SetupPassPerPrimArgs(context);
		GfxDrawPrimArgs drawArgs;
		drawArgs.vertexCount = 0x9000 - sparkData->baseVertex;  // what is left of the mesh
		drawArgs.triCount = sparkData->triCount;
		drawArgs.baseIndex = 0;
		VkDrawTriangles(&state->prim, &drawArgs);
		if (++iter->current == iter->end)
			return;
		sparkSurf = *iter->current;
	} while (sparkSurf.materialSortedIndex == materialSortedIndex);
}

// For R_TessParticleCloudList (Store 1401BAFE0).
extern "C" void Vk_R_TessParticleCloudList(const GfxDrawListArgs *args, GfxCloudSurfIter *iter)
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
		VkSetIndexBuffer(&state->prim, particleCloudSparkIndexBuffer);
		VkSetOneStream(&state->prim, particleCloudSparkVertexBuffer, 0, 0x14);
		vertexCount = 8;
		triCount = 6;
	}
	else
	{
		VkSetIndexBuffer(&state->prim, particleCloudIndexBuffer);
		VkSetOneStream(&state->prim, particleCloudVertexBuffer, 0, 0x14);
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
	VkDrawTriangles(&state->prim, &drawArgs);
}

// For R_TessTrianglesPreTessList (Store 1401BB220).
extern "C" void Vk_R_TessTrianglesPreTessList(const GfxDrawListArgs *args, GfxBspPreTessSurfIter *iter)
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
	VkSetIndexBuffer(&state->prim, source->data->preTessIb);
	R_SetupPassPerObjectArgs(context);
	R_SetupPassPerPrimArgs(context);
	if (baseTechType == 9)  // TECHNIQUE_LIT
		R_DrawBspDrawSurfsLitPreTess(iter, context);
	else
		R_DrawBspDrawSurfsPreTess(iter, context, baseTechType);
}

// ---- models --------------------------------------------------------------------------------------------------------
// For sub_1401D6FE0 (Store 1401D6FE0).
extern "C" void Vk_sub_1401D6FE0(GfxCmdBufState *state, const XSurface *surf)
{
	IDirect3DIndexBuffer9 *ib = DB_GetIndexBuffer(surf->zoneHandle);
	VkSetIndexBuffer(&state->prim, ib);
	unsigned int stride = XSurfaceGetVert0Size(surf);
	IDirect3DVertexBuffer9 *vb;
	int offset;
	DB_GetVertexBufferAndOffset(surf->zoneHandle, (int)(long long)surf->verts0, &vb, &offset);
	VkSetOneStream(&state->prim, vb, offset, stride);
}

// A model surface's draw arguments, with its zone's index buffer set (R_SetupStaticModelPrim, r_draw_staticmodel.cpp:287).
static inline void R_SetupStaticModelPrim(GfxCmdBufState *state, const XSurface *surf, GfxDrawPrimArgs *args)
{
	args->vertexCount = surf->vertCount;
	args->triCount = surf->triCount;
	IDirect3DIndexBuffer9 *ib;
	DB_GetIndexBufferAndBase(surf->zoneHandle, surf->triIndices, &ib, &args->baseIndex);
	VkSetIndexBuffer(&state->prim, ib);
}

static inline void R_SetStaticModelVertexBuffer(GfxCmdBufState *state, const XSurface *surf)
{
	unsigned int stride = XSurfaceGetVert0Size(surf);
	IDirect3DVertexBuffer9 *vb;
	int offset;
	DB_GetVertexBufferAndOffset(surf->zoneHandle, (int)(long long)surf->verts0, &vb, &offset);
	VkSetOneStream(&state->prim, vb, offset, stride);
}

// For sub_1401D5190 (Store 1401D5190). Each surface with every model of its list: placement, lighting, the draw.
extern "C" void Vk_sub_1401D5190(GfxStaticModelDrawStream *drawStream, const GfxCmdBufContext *context)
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
		VkDraw_ModelsBegin(&state->prim, (u32)args.baseIndex, (u32)args.triCount, smodelCount);
		do
		{
			const GfxStaticModelDrawInst *drawInst = &drawInsts[smodelList[i]];
			R_DrawStaticModel_SetPlacement(drawInst, source);
			if (drawInst->lightingHandle != 1)
				R_SetModelLightingCoordsForSource(drawInst->lightingHandle, source);
			sub_1401EA350(&drawInst->groundLighting, source);
			R_SetupPassPerPrimArgs(*context);  // vertex constants, and nothing else
			VkDraw_Model();
		} while (++i < smodelCount);
		VkDraw_ModelsEnd();
	} while (--surfCount);
}

// For sub_1401D5BC0 (Store 1401D5BC0). The same without lighting, for the depth passes.
extern "C" void Vk_sub_1401D5BC0(GfxSModelSurfIter *iter, const GfxCmdBufContext *context)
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
		VkDraw_ModelsBegin(&state->prim, (u32)args.baseIndex, (u32)args.triCount, smodelCount);
		do
		{
			R_DrawStaticModel_SetPlacement(&drawInsts[list->smodels[i]], source);
			R_SetupPassPerPrimArgs(*context);
			VkDraw_Model();
		} while (++i < smodelCount);
		VkDraw_ModelsEnd();
	} while (--surfCount);
}

// For sub_1401D5E90 (Store 1401D5E90). Models whose vertices are placed already: one draw for all of a surface's.
extern "C" void Vk_sub_1401D5E90(GfxSModelSurfIter *iter, unsigned int header, const GfxCmdBufContext *context)
{
	R_SetupPassPerPrimArgs(*context);
	GfxCmdBufState *state = context->state;
	VkSetIndexBuffer(&state->prim, context->source->data->preTessIb);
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
		VkSetOneStream(&state->prim, data_14419D0F0, offset, 0x20);
		VkDrawTriangles(&state->prim, &args);
	} while (--surfCount);
}

// For R_DrawXModelSkinnedModelSurf (Store 1401BA1F0).
extern "C" void Vk_R_DrawXModelSkinnedModelSurf(const GfxCmdBufContext *context, const GfxModelSkinnedSurface *modelSurf)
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
	VkSetIndexBuffer(prim, ib);
	VkSetOneStream(prim, (IDirect3DVertexBuffer9 *)local.source->data->skinnedCacheVb->buffer, offset, 0x20);
	VkDrawTriangles(prim, &args);
}

// ---- shadow maps ---------------------------------------------------------------------------------------------------
static void SetShadowmapPolygonOffset(const dvar_t *scale, const dvar_t *bias)
{
	VkSetPolygonOffset(scale->current.value, bias->current.value * (1.0f / 65536.0f));
}

// For R_DrawSunShadowMapCallback (Store 1401D6120).
extern "C" void Vk_R_DrawSunShadowMapCallback(const void *userData, GfxCmdBufContext context)
{
	const GfxDrawSunShadowMapData *data = (const GfxDrawSunShadowMapData *)userData;
	int partitionIndex = data->partitionIndex;
	R_SetRenderTarget(context, data->renderTargetId);
	if (!partitionIndex)
		R_ClearScreen(context.state->prim.device, 3, shadowmapClearColor, 1.0f, 0, nullptr);  // D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER
	GfxViewport scissor = data->partition->viewport;
	scissor.y += data->shadowmapSize * partitionIndex;
	R_HW_EnableScissor(context, &scissor);
	SetShadowmapPolygonOffset(sm_sunPolygonOffsetScale, sm_sunPolygonOffsetBias);
	R_DrawSurfs_Unsorted(context, data->drawList);
	R_HW_DisableScissor(context.state);
}

// For R_DrawSpotShadowMapCallback (Store 1401B8C70).
extern "C" void Vk_R_DrawSpotShadowMapCallback(const void *userData, GfxCmdBufContext context)
{
	const GfxDrawSpotShadowMapData *data = (const GfxDrawSpotShadowMapData *)userData;
	const GfxSpotShadow *spotShadow = data->spotShadow;
	const GfxDrawList *drawList = data->drawList;
	R_SetRenderTarget(context, spotShadow->renderTargetId);
	if (spotShadow->clearScreen)
		R_ClearScreen(context.state->prim.device, 3, shadowmapClearColor, 1.0f, 0, nullptr);  // D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER
	if (spotShadow->renderTargetId == 10)
		SetShadowmapPolygonOffset(data_14442EF08, data_14442EF00);
	else
		SetShadowmapPolygonOffset(sm_spotPolygonOffsetScale, sm_spotPolygonOffsetBias);
	if (!data_14442F424)
		R_DrawQuadMesh(context, data_144431B08, spotShadow->clearMesh);
	R_DrawSurfs_Unsorted(context, drawList);
}
