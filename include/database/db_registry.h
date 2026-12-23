// database/db_registry.h: the zones' graphics buffers (PC), as far as reconstructed.
#pragma once

struct IDirect3DVertexBuffer9;
struct IDirect3DIndexBuffer9;

// A loaded zone (XZone, the Store's x64 layout, as far as read): every model and world surface of a zone shares the
// zone's one vertex buffer and one index buffer; a surface's pointers are positions in the zone's memory, turned into
// buffer offsets against the zone's bases.
struct XZone
{
	char unknown0[0x60];
	int vertexBase;                       // the zone memory where its vertices start (compared as 32 bits)
	char unknown64[0x70 - 0x64];
	const unsigned short *indexBase;      // the zone memory where its indices start
	char unknown78[0xA0 - 0x78];
	IDirect3DVertexBuffer9 *vertexBuffer;
	IDirect3DIndexBuffer9 *indexBuffer;
	char unknownB0[0x108 - 0xB0];
};
static_assert(__builtin_offsetof(XZone, vertexBuffer) == 0xA0, "XZone::vertexBuffer (Store)");
static_assert(sizeof(XZone) == 0x108, "XZone (Store)");

extern XZone g_zones[];

struct Material;
extern Material data_1414D5308[];  // the material pool's entries
Material *DB_GetMaterialAtIndex(unsigned int index);

unsigned long long sub_14010C4C0(unsigned char zoneHandle, int indices);
IDirect3DIndexBuffer9 *DB_GetIndexBuffer(unsigned char zoneHandle);
void DB_GetIndexBufferAndBase(unsigned char zoneHandle, const void *indices, IDirect3DIndexBuffer9 **ib, int *baseIndex);
void DB_GetVertexBufferAndOffset(unsigned char zoneHandle, int verts, IDirect3DVertexBuffer9 **vb, int *vertexOffset);
