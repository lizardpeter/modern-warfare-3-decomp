// gfx_d3d/r_draw_bsp.h: drawing the world's surfaces, as far as reconstructed.
#pragma once

#include "gfx_d3d/r_state.h"

struct srfTriangles_t
{
	unsigned int vertexLayerData;
	int firstVertex;
	unsigned short vertexCount;
	unsigned short triCount;
	unsigned int baseIndex;
};
static_assert(sizeof(srfTriangles_t) == 0x10, "srfTriangles_t (Store)");

// A world surface (GfxSurface).
struct GfxSurface
{
	srfTriangles_t tris;
	Material *material;
	unsigned int laf;  // packed, from the low byte: lightmapIndex, reflectionProbeIndex, primaryLightIndex, flags
};
static_assert(__builtin_offsetof(GfxSurface, laf) == 0x18, "GfxSurface::laf (Store)");
static_assert(sizeof(GfxSurface) == 0x20, "GfxSurface (Store)");

struct GfxTexture
{
	IDirect3DBaseTexture9 *basemap;
};

// The world's textures and vertex buffers (GfxWorldDraw, as far as read): the reflection probes' and lightmaps'
// textures, the vertices, and the layer data blended surfaces add.
struct GfxWorldDraw
{
	char unknown0[0x18];
	const GfxTexture *reflectionProbeTextures;
	char unknown20[0x48 - 0x20];
	const GfxTexture *lightmapPrimaryTextures;
	const GfxTexture *lightmapSecondaryTextures;
	char unknown58[0x78 - 0x58];
	IDirect3DVertexBuffer9 *worldVb;  // vd.worldVb
	char unknown80[0x90 - 0x80];
	IDirect3DVertexBuffer9 *layerVb;  // vld.layerVb
};
static_assert(__builtin_offsetof(GfxWorldDraw, reflectionProbeTextures) == 0x18, "reflectionProbeTextures (Store)");
static_assert(__builtin_offsetof(GfxWorldDraw, lightmapPrimaryTextures) == 0x48, "lightmapPrimaryTextures (Store)");
static_assert(__builtin_offsetof(GfxWorldDraw, lightmapSecondaryTextures) == 0x50, "lightmapSecondaryTextures (Store)");
static_assert(__builtin_offsetof(GfxWorldDraw, layerVb) == 0x90, "GfxWorldDraw::vld.layerVb (Store)");

extern const GfxWorldDraw *g_worldDraw;
extern const unsigned int g_layerDataStride[];

void R_SetStreamsForBspSurface(GfxCmdBufPrimState *state, const srfTriangles_t *tris);

// The world surfaces being drawn: per run of surfaces with consecutive indices, how many follow the first (15 bits;
// the top bit ends the list), then the first one's index.
struct GfxBspSurfIter
{
	const unsigned short *current;
};

// GfxTrianglesDrawStream: the textures are those the device has on samplers 1 to 3, or null when the pass doesn't
// use them.
struct GfxTrianglesDrawStream
{
	GfxBspSurfIter *bspSurfIter;
	const GfxTexture *reflectionProbeTexture;
	const GfxTexture *lightmapPrimaryTexture;
	const GfxTexture *lightmapSecondaryTexture;
	unsigned int customSamplerFlags;  // MaterialPass::customSamplerFlags
};
static_assert(__builtin_offsetof(GfxTrianglesDrawStream, customSamplerFlags) == 0x20, "customSamplerFlags (Store)");

void R_DrawTrianglesLit(GfxTrianglesDrawStream *drawStream, GfxCmdBufPrimState *primState);

// World surfaces whose indices are already together in the frame's pre-tessellated index buffer (PC only; written by
// 1401BE6F0).
struct GfxBspPreTessSurf
{
	unsigned int drawGroup;  // the low 14 bits: the material's sorted index
	unsigned char lightmapIndex;
	unsigned char reflectionProbeIndex;
	unsigned short triCount;
	int baseIndex;
	int firstVertex;
	IDirect3DVertexBuffer9 *vb;
	int vertexCount;
};
static_assert(__builtin_offsetof(GfxBspPreTessSurf, vb) == 0x10, "GfxBspPreTessSurf::vb (Store)");
static_assert(sizeof(GfxBspPreTessSurf) == 0x20, "GfxBspPreTessSurf (Store)");

struct GfxBspPreTessSurfIter
{
	const GfxBspPreTessSurf *current;
	const GfxBspPreTessSurf *end;
};

extern const unsigned short data_14442F500[];  // rgp.sortedMaterials

void R_DrawBspDrawSurfsLitPreTess(GfxBspPreTessSurfIter *iter, GfxCmdBufContext context);
void R_DrawBspDrawSurfsPreTess(GfxBspPreTessSurfIter *iter, GfxCmdBufContext context, int baseTechType);
