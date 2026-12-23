// gfx_d3d/r_state_vertex.h: vertex declarations, as far as reconstructed.
#pragma once

#include "gfx_d3d/r_state.h"

// Where a vertex type keeps an attribute: its stream (0xFF: it has none), byte offset and D3DDECLTYPE.
struct stream_source_info_t
{
	unsigned char Stream;
	unsigned char Offset;
	unsigned char Type;
};

// The shader input an attribute goes to.
struct stream_dest_info_t
{
	unsigned char Usage;
	unsigned char UsageIndex;
};

extern const stream_source_info_t s_streamSourceInfo[16][9];
extern const stream_dest_info_t s_streamDestInfo[];

void Load_BuildVertexDecl(MaterialVertexDeclaration **mtlVertDecl);
void sub_140202610(MaterialVertexStreamRouting *routing, int streamCount);
