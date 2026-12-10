// gfx_d3d/r_draw_bsp.h: drawing the world's surfaces, as far as reconstructed.
#pragma once

#include "gfx_d3d/r_state.h"

struct srfTriangles_t
{
	unsigned int vertexLayerData;
	int firstVertex;
};

// The world's vertex buffers (GfxWorldDraw, as far as read): the vertices, and the layer data blended surfaces add.
struct GfxWorldDraw
{
	char unknown0[0x78];
	IDirect3DVertexBuffer9 *worldVb;  // vd.worldVb
	char unknown80[0x90 - 0x80];
	IDirect3DVertexBuffer9 *layerVb;  // vld.layerVb
};
static_assert(__builtin_offsetof(GfxWorldDraw, layerVb) == 0x90, "GfxWorldDraw::vld.layerVb (Store)");

extern const GfxWorldDraw *g_worldDraw;
extern const unsigned int g_layerDataStride[];

void R_SetStreamsForBspSurface(GfxCmdBufPrimState *state, const srfTriangles_t *tris);
