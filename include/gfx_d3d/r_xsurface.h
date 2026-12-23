// gfx_d3d/r_xsurface.h: model surfaces, as far as reconstructed.
#pragma once

// A model surface (XSurface, the Store's x64 layout, as far as read).
struct XSurface
{
	unsigned char tileMode;
	bool deformed;
	unsigned short vertCount;
	unsigned short triCount;
	unsigned char zoneHandle;
	char unknown7;
	unsigned short baseTriIndex;
	unsigned short baseVertIndex;
	char unknownC[0x10 - 0xC];
	const unsigned short *triIndices;
	char unknown18[0x28 - 0x18];
	const void *verts0;  // a position in its zone's memory (only the low 32 bits are used)
	char unknown30[0x58 - 0x30];
};
static_assert(sizeof(XSurface) == 0x58, "XSurface (Store)");
static_assert(__builtin_offsetof(XSurface, zoneHandle) == 6, "XSurface::zoneHandle (Store)");
static_assert(__builtin_offsetof(XSurface, verts0) == 0x28, "XSurface::verts0 (Store)");

unsigned int XSurfaceGetVert0Size(const XSurface *surf);
unsigned int XSurfaceGetNumTris(const XSurface *surf);
unsigned int XSurfaceGetNumVerts(const XSurface *surf);
