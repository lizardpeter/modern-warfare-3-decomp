// database/db_registry.cpp: the Store build's code, as far as it is reconstructed.
#include "database/db_registry.h"
#include "gfx_d3d/r_state.h"  // Material

// Store 14010C4C0  database/db_registry.cpp (PC only)
// The first index of a zone's indices at `indices` (as a 32-bit address), in the zone's index buffer.
unsigned long long sub_14010C4C0(unsigned char zoneHandle, int indices)
{
	return (unsigned long long)(long long)(indices - (int)(long long)g_zones[zoneHandle].indexBase) >> 1;
}

// Store 14010C4E0  database/db_registry.cpp (PC only)
IDirect3DIndexBuffer9 *DB_GetIndexBuffer(unsigned char zoneHandle)
{
	return g_zones[zoneHandle].indexBuffer;
}

// Store 14010C500  database/db_registry.cpp (PC only)
void DB_GetIndexBufferAndBase(unsigned char zoneHandle, const void *indices, IDirect3DIndexBuffer9 **ib, int *baseIndex)
{
	*ib = g_zones[zoneHandle].indexBuffer;
	*baseIndex = (int)((unsigned long long)((const char *)indices - (const char *)g_zones[zoneHandle].indexBase) >> 1);
}

// Store 14010C540  database/db_registry.cpp:6853
Material *DB_GetMaterialAtIndex(unsigned int index)
{
	return &data_1414D5308[index];
}

// Store 14010C6D0  database/db_registry.cpp (PC only)
void DB_GetVertexBufferAndOffset(unsigned char zoneHandle, int verts, IDirect3DVertexBuffer9 **vb, int *vertexOffset)
{
	*vertexOffset = verts - g_zones[zoneHandle].vertexBase;
	*vb = g_zones[zoneHandle].vertexBuffer;
}
