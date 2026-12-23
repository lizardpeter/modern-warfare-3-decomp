// gfx_d3d/rb_tess.h: drawing the surface lists, as far as reconstructed.
#pragma once

#include "gfx_d3d/r_draw_bsp.h"
#include "gfx_d3d/r_state.h"

// MaterialVertexDeclType, the PC's values, as far as used.
enum MaterialVertexDeclType
{
	VERTDECL_WORLD = 2,  // then the world vertices with layer data, by MaterialTechniqueSet::worldVertFormat
	VERTDECL_POS_TEX = 14,
};

// What a list is drawn with (GfxDrawListArgs, as far as read).
struct GfxDrawListInfo;
struct GfxDrawListArgs
{
	GfxCmdBufContext context;
	const GfxDrawListInfo *listInfo;
	int baseTechType;  // MaterialTechniqueType
};
static_assert(__builtin_offsetof(GfxDrawListArgs, baseTechType) == 0x18, "GfxDrawListArgs::baseTechType (Store)");

struct GfxSparkSurf
{
	unsigned short materialSortedIndex;
	unsigned short sparkDataIndex;
};
struct GfxSparkSurfIter
{
	const GfxSparkSurf *current;
	const GfxSparkSurf *end;
};

struct GfxCloudSurf
{
	unsigned short materialSortedIndex;
	unsigned char cloudDataIndex;
	unsigned char surfType;
};
struct GfxCloudSurfIter
{
	const GfxCloudSurf *current;
	const GfxCloudSurf *end;
};

// The constants every draw list shares (g_drawConsts).
extern const GfxScaledPlacement data_14418F140;    // identityPlacement
extern IDirect3DVertexBuffer9 *data_14418F168;     // particleCloudVertexBuffer
extern IDirect3DIndexBuffer9 *data_14418F170;      // particleCloudIndexBuffer
extern IDirect3DVertexBuffer9 *data_14418F178;     // particleCloudSparkVertexBuffer
extern IDirect3DIndexBuffer9 *data_14418F180;      // particleCloudSparkIndexBuffer

struct GfxParticleCloud;
void R_SetParticleCloudConstants(GfxCmdBufSourceState *source, const GfxParticleCloud *cloud, int index);
void R_TessSparkSurfList(const GfxDrawListArgs *args, GfxSparkSurfIter *iter);
void R_TessParticleCloudList(const GfxDrawListArgs *args, GfxCloudSurfIter *iter);
void R_TessTrianglesPreTessList(const GfxDrawListArgs *args, GfxBspPreTessSurfIter *iter);
