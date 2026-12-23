// gfx_d3d/r_state_vertex.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_state_vertex.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_buffers.h"
#include "qcommon/dvar.h"

// Material_BuildVertexDecl (r_state_vertex.cpp:852): a shader's inputs taken from one vertex type, ordered by stream
// (those of one stream stay in routing order), or null when the vertex type lacks one of them.
static inline IDirect3DVertexDeclaration9 *Material_BuildVertexDecl(const MaterialStreamRouting *routing,
	int streamCount, const stream_source_info_t *sourceTable)
{
	D3DVERTEXELEMENT9 elements[256];
	IDirect3DVertexDeclaration9 *decl = nullptr;
	long long count = 0;
	do
	{
		const stream_source_info_t *source = &sourceTable[routing->source];
		if (source->Stream == 0xFF)
			return nullptr;
		const stream_dest_info_t *dest = &s_streamDestInfo[routing->dest];
		long long at = count;
		for (; at > 0 && elements[at - 1].Stream > source->Stream; --at)
			elements[at] = elements[at - 1];
		elements[at].Stream = source->Stream;
		elements[at].Offset = source->Offset;
		elements[at].Type = source->Type;
		elements[at].Method = 0;
		elements[at].Usage = dest->Usage;
		elements[at].UsageIndex = dest->UsageIndex;
		++count;
		++routing;
	} while (--streamCount);
	elements[count] = {0xFF, 0, 17, 0, 0, 0};  // D3DDECL_END
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->CreateVertexDeclaration(device, elements, &decl);
	return decl;
}

static inline void R_BuildVertexDecls(MaterialVertexStreamRouting *routing, int streamCount)
{
	if (!r_loadForRenderer->current.enabled || !streamCount)
	{
		for (int type = 0; type < 16; ++type)
			routing->decl[type] = nullptr;
		return;
	}
	for (int type = 0; type < 16; ++type)
		routing->decl[type] = Material_BuildVertexDecl(routing->data, streamCount, s_streamSourceInfo[type]);
}

// Store 1402023E0  gfx_d3d/r_state_vertex.cpp:927
// Builds a vertex declaration asset's declaration for every vertex type.
void Load_BuildVertexDecl(MaterialVertexDeclaration **mtlVertDecl)
{
	R_BuildVertexDecls(&(*mtlVertDecl)->routing, (*mtlVertDecl)->streamCount);
}

// Store 140202610  gfx_d3d/r_state_vertex.cpp (PC only: the zone loader's form of the same)
void sub_140202610(MaterialVertexStreamRouting *routing, int streamCount)
{
	R_BuildVertexDecls(routing, streamCount);
}
