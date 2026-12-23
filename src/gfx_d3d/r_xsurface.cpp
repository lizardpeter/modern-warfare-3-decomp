// gfx_d3d/r_xsurface.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_xsurface.h"

// Store 1400F4640  gfx_d3d/r_xsurface.cpp:164
// The PC's model vertices are all GfxPackedVertex.
unsigned int XSurfaceGetVert0Size(const XSurface *surf)
{
	(void)surf;
	return 0x20;
}

// Store 14020B240  gfx_d3d/r_xsurface.cpp
unsigned int XSurfaceGetNumTris(const XSurface *surf)
{
	return surf->triCount;
}

// Store 14020B250  gfx_d3d/r_xsurface.cpp
unsigned int XSurfaceGetNumVerts(const XSurface *surf)
{
	return surf->vertCount;
}
