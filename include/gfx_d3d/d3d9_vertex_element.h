// gfx_d3d/d3d9_vertex_element.h: Direct3D 9's vertex declaration element, apart from d3d9_device.h so code built without
// windows.h can have it.
#pragma once

struct D3DVERTEXELEMENT9
{
	unsigned short Stream;
	unsigned short Offset;
	unsigned char Type;
	unsigned char Method;
	unsigned char Usage;
	unsigned char UsageIndex;
};
static_assert(sizeof(D3DVERTEXELEMENT9) == 8, "D3DVERTEXELEMENT9");
