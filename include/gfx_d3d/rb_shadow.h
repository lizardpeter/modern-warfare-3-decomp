// gfx_d3d/rb_shadow.h: the sun and spot shadow maps' draw callbacks, as far as reconstructed.
#pragma once

#include "gfx_d3d/r_state.h"

struct GfxDrawList;

// The part of a GfxSunShadowPartition read here: where its shadow map is drawn.
struct GfxSunShadowPartition
{
	GfxViewport viewport;
	GfxViewParms viewParms;
};
static_assert(sizeof(GfxSunShadowPartition) == 0x160, "GfxSunShadowPartition (Store)");

// What R_DrawSunShadowMap (1401D6020) hands its callback.
struct GfxDrawSunShadowMapData
{
	int partitionIndex;
	const GfxSunShadowPartition *partition;
	const GfxDrawList *drawList;
	int shadowmapSize;  // one partition's side; the partitions are stacked in the target
	int renderTargetId;
};
static_assert(__builtin_offsetof(GfxDrawSunShadowMapData, partition) == 8, "partition (Store)");
static_assert(__builtin_offsetof(GfxDrawSunShadowMapData, shadowmapSize) == 0x18, "shadowmapSize (Store)");
static_assert(__builtin_offsetof(GfxDrawSunShadowMapData, renderTargetId) == 0x1C, "renderTargetId (Store)");

struct GfxSpotShadow
{
	char unknown0[0x60];
	GfxViewport viewport;
	GfxViewParms viewParms;
	char unknown1C0[0x10];
	int renderTargetId;
	char unknown1D4[0x1E4 - 0x1D4];
	int clearScreen;               // the first shadow in its target clears it
	const GfxMeshData *clearMesh;  // a quad over this shadow's part of the target
};
static_assert(__builtin_offsetof(GfxSpotShadow, viewport) == 0x60, "GfxSpotShadow::viewport (Store)");
static_assert(__builtin_offsetof(GfxSpotShadow, viewParms) == 0x70, "GfxSpotShadow::viewParms (Store)");
static_assert(__builtin_offsetof(GfxSpotShadow, renderTargetId) == 0x1D0, "GfxSpotShadow::renderTargetId (Store)");
static_assert(__builtin_offsetof(GfxSpotShadow, clearScreen) == 0x1E4, "GfxSpotShadow::clearScreen (Store)");
static_assert(__builtin_offsetof(GfxSpotShadow, clearMesh) == 0x1E8, "GfxSpotShadow::clearMesh (Store)");
static_assert(sizeof(GfxSpotShadow) == 0x1F0, "GfxSpotShadow (Store)");

// What R_DrawSpotShadowMap (1401B8BA0) hands its callback.
struct GfxDrawSpotShadowMapData
{
	const GfxSpotShadow *spotShadow;
	const GfxDrawList *drawList;
};

extern const dvar_t *sm_sunPolygonOffsetScale;
extern const dvar_t *sm_sunPolygonOffsetBias;
extern const dvar_t *sm_spotPolygonOffsetScale;
extern const dvar_t *sm_spotPolygonOffsetBias;
extern const dvar_t *data_14442EF08;  // registered under sm_spotPolygonOffsetScale's name; for render target 10
extern const dvar_t *data_14442EF00;  // registered under sm_spotPolygonOffsetBias's name; for render target 10
extern bool data_14442F424;           // the shadow maps are depth textures (gfxMetrics)
extern Material *data_144431B08;      // the material that clears shadow maps held in a colour target

// The depth bias a shadow map is drawn with. A device without slope scaled bias gets twice the constant one.
inline void R_SetShadowmapPolygonOffset(IDirect3DDevice9 *device, float scale, float bias)
{
	bias *= 1.0f / 65536.0f;
	unsigned int bits;
	if (g_slopeScaleDepthBias)
	{
		__builtin_memcpy(&bits, &scale, sizeof(bits));
		device->lpVtbl->SetRenderState(device, 0xAF, bits);  // D3DRS_SLOPESCALEDEPTHBIAS
	}
	else
		bias += bias;
	__builtin_memcpy(&bits, &bias, sizeof(bits));
	device->lpVtbl->SetRenderState(device, 0xC3, bits);  // D3DRS_DEPTHBIAS
}

void R_DrawSunShadowMapCallback(const void *userData, GfxCmdBufContext context);
void R_DrawSpotShadowMapCallback(const void *userData, GfxCmdBufContext context);
