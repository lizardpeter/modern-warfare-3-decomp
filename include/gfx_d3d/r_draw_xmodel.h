// gfx_d3d/r_draw_xmodel.h: drawing models, as far as reconstructed.
#pragma once

#include "gfx_d3d/r_state.h"
#include "gfx_d3d/r_xsurface.h"

// A skinned model surface to draw (GfxModelSkinnedSurface, as far as read).
struct GfxModelSkinnedSurface
{
	int skinnedCachedOffset;  // its vertices in the frame's skinned vertex cache, or negative: only in memory
	char unknown4[0x20 - 4];
	const XSurface *xsurf;
	const void *skinnedVert;
};
static_assert(__builtin_offsetof(GfxModelSkinnedSurface, xsurf) == 0x20, "GfxModelSkinnedSurface::xsurf (Store)");

void R_DrawXModelSkinnedUncached(const GfxCmdBufContext *context, const XSurface *xsurf, const void *skinnedVert);
void R_DrawXModelSkinnedModelSurf(const GfxCmdBufContext *context, const GfxModelSkinnedSurface *modelSurf);
