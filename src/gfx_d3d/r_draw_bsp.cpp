// gfx_d3d/r_draw_bsp.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_draw_bsp.h"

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
