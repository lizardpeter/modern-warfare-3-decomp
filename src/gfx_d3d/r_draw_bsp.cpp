// gfx_d3d/r_draw_bsp.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_draw_bsp.h"
#include "database/db_registry.h"
#include "gfx_d3d/r_draw_staticmodel.h"  // GfxWorld

// Store 1401D3B00  gfx_d3d/r_draw_bsp.cpp:174
// A world surface's vertices (GfxWorldVertex, 0x2C bytes) on stream 0, and on stream 1 its layer data when the vertex
// declaration has some, or nothing.
void R_SetStreamsForBspSurface(GfxCmdBufPrimState *state, const srfTriangles_t *tris)
{
	unsigned int layerStride = g_layerDataStride[state->vertDeclType];
	unsigned int offset = tris->firstVertex * 0x2C;
	if (!layerStride)
		R_SetStreamSourceInline(state, g_worldDraw->worldVb, offset, 0x2C);
	else
		R_SetDoubleStreamSource(state, g_worldDraw->worldVb, offset, 0x2C, g_worldDraw->layerVb, tris->vertexLayerData,
			layerStride);
}

// Puts a texture on a sampler of the world's (1: reflection probe, 2: primary lightmap, 3: secondary lightmap) unless
// it is there already; a pass that doesn't use the sampler forgets what was.
static inline void R_SetBspTexture(IDirect3DDevice9 *device, unsigned int sampler, bool used,
	const GfxTexture *texture, const GfxTexture **current)
{
	if (!used)
	{
		*current = nullptr;
	}
	else if (*current != texture)
	{
		*current = texture;
		device->lpVtbl->SetTexture(device, sampler, texture->basemap);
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
	R_DrawIndexedPrimitive(primState, &args);
	*triCount = 0;
	*baseIndex = -1;
}

// Store 1401D3780  gfx_d3d/r_draw_bsp.cpp:237 (the PC version)
// Draws runs of world surfaces with their reflection probes and lightmaps. The PC copies the indices of runs that
// share textures and vertices into the dynamic index buffer and draws them together, before anything changes or the
// buffer would start over. The vertex count is the largest surface's so far: it isn't reset between draws.
void R_DrawTrianglesLit(GfxTrianglesDrawStream *drawStream, GfxCmdBufPrimState *primState)
{
	GfxBspSurfIter *iter = drawStream->bspSurfIter;
	const GfxTexture *reflectionProbeTexture = drawStream->reflectionProbeTexture;
	const GfxTexture *lightmapPrimaryTexture = drawStream->lightmapPrimaryTexture;
	const GfxTexture *lightmapSecondaryTexture = drawStream->lightmapSecondaryTexture;
	unsigned int customSamplerFlags = drawStream->customSamplerFlags;
	IDirect3DDevice9 *device = primState->device;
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
			R_SetBspTexture(device, 1, customSamplerFlags & 1, &reflectionProbeTextures[laf >> 8 & 0xFF],
				&reflectionProbeTexture);
			R_SetBspTexture(device, 3, customSamplerFlags & 4, &lightmapSecondaryTextures[lightmapIndex],
				&lightmapSecondaryTexture);
			R_SetBspTexture(device, 2, customSamplerFlags & 2, &lightmapPrimaryTextures[lightmapIndex],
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

// Store 1401B9F10  gfx_d3d/r_draw_bsp.cpp (PC only)
// Draws a draw group's pre-tessellated world surfaces lit, one draw each: its reflection probe and lightmaps when
// they change, its vertices when they do.
void R_DrawBspDrawSurfsLitPreTess(GfxBspPreTessSurfIter *iter, GfxCmdBufContext context)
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
	IDirect3DDevice9 *device = state->prim.device;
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
			R_SetBspTexture(device, 1, customSamplerFlags & 1, &reflectionProbeTextures[reflectionProbeIndex],
				&reflectionProbeTexture);
			R_SetBspTexture(device, 3, customSamplerFlags & 4, &lightmapSecondaryTextures[lightmapIndex],
				&lightmapSecondaryTexture);
			R_SetBspTexture(device, 2, customSamplerFlags & 2, &lightmapPrimaryTextures[lightmapIndex],
				&lightmapPrimaryTexture);
		}
		if (firstVertex != surf->firstVertex)
		{
			firstVertex = surf->firstVertex;
			R_SetStreamSourceInline(&state->prim, surf->vb, firstVertex * 0x2C, 0x2C);
		}
		GfxDrawPrimArgs args;
		args.vertexCount = surf->vertexCount;
		args.triCount = surf->triCount;
		args.baseIndex = surf->baseIndex;
		R_DrawIndexedPrimitive(&state->prim, &args);
		surf = ++iter->current;
	} while (surf != iter->end && drawGroup == surf->drawGroup);
	state->samplerImage[1] = (const GfxImage *)reflectionProbeTexture;
	state->samplerImage[3] = (const GfxImage *)lightmapSecondaryTexture;
	state->samplerImage[2] = (const GfxImage *)lightmapPrimaryTexture;
}

// Store 1401B9D40  gfx_d3d/r_draw_bsp.cpp (PC only)
// Draws pre-tessellated world surfaces unlit, joining those whose indices follow each other. In the depth and shadow
// passes it goes on past the draw group while the next material's technique is the same standard one (the technique
// flag) and culls alike, since such materials draw the same.
void R_DrawBspDrawSurfsPreTess(GfxBspPreTessSurfIter *iter, GfxCmdBufContext context, int baseTechType)
{
	GfxCmdBufState *state = context.state;
	const GfxBspPreTessSurf *surf = iter->current;
	unsigned int drawGroup = surf->drawGroup;
	unsigned char stateFlags = state->material->stateFlags;
	unsigned int stateFlagsMask;
	unsigned int standardFlag;
	if (baseTechType <= 1)  // TECHNIQUE_DEPTH_PREPASS, TECHNIQUE_BUILD_FLOAT_Z
	{
		standardFlag = state->technique->flags & (baseTechType == 1 ? 8 : 4);
		stateFlagsMask = 1;
	}
	else if (baseTechType <= 3)  // TECHNIQUE_BUILD_SHADOWMAP_DEPTH, TECHNIQUE_BUILD_SHADOWMAP_COLOR
	{
		standardFlag = state->technique->flags & 0x10;
		stateFlagsMask = 0x40;
	}
	else
	{
		standardFlag = 0;
		stateFlagsMask = 0;
	}
	GfxDrawPrimArgs args;
	args.vertexCount = surf->vertexCount;
	args.triCount = surf->triCount;
	args.baseIndex = surf->baseIndex;
	int firstVertex = surf->firstVertex;
	R_SetStreamSource(&state->prim, surf->vb, firstVertex * 0x2C, 0x2C);
	while (++iter->current != iter->end)
	{
		surf = iter->current;
		if (drawGroup != surf->drawGroup)
		{
			if (!standardFlag)
				break;
			const Material *material = DB_GetMaterialAtIndex(data_14442F500[surf->drawGroup & 0x3FFF]);
			if (stateFlagsMask & (material->stateFlags ^ stateFlags))
				break;
			const MaterialTechnique *technique =
				material->techniqueSet->remappedTechniqueSet->techniques[baseTechType];
			if (!technique || !(standardFlag & technique->flags))
				break;
			drawGroup = surf->drawGroup;
		}
		if (args.baseIndex + args.triCount * 3 == surf->baseIndex && firstVertex == surf->firstVertex)
		{
			args.triCount += surf->triCount;
			continue;
		}
		R_DrawIndexedPrimitive(&state->prim, &args);
		args.triCount = surf->triCount;
		args.baseIndex = surf->baseIndex;
		if (firstVertex != surf->firstVertex)
		{
			args.vertexCount = surf->vertexCount;
			firstVertex = surf->firstVertex;
			R_SetStreamSource(&state->prim, surf->vb, firstVertex * 0x2C, 0x2C);
		}
	}
	R_DrawIndexedPrimitive(&state->prim, &args);
}
