// gfx_d3d/r_buffers.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_buffers.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_state.h"
#include "gfx_d3d/r_draw_staticmodel.h"
#include "qcommon/dvar.h"

#include <stdlib.h>
#include <string.h>

static inline IDirect3DDevice9 *R_Device()
{
	return (IDirect3DDevice9 *)dx.device;
}

// Store 1401C1F60  gfx_d3d/r_buffers.cpp (PC)
// A write-only dynamic vertex buffer in the default pool; failing to make one is fatal. Without r_loadForRenderer (a
// dedicated server) nothing is made.
void *R_AllocDynamicVertexBuffer(IDirect3DVertexBuffer9 **vb, int sizeInBytes)
{
	if (!r_loadForRenderer->current.enabled)
		return nullptr;
	long hr = R_Device()->lpVtbl->CreateVertexBuffer(R_Device(), sizeInBytes, 0x208, 0, 0, vb, nullptr);  // DYNAMIC | WRITEONLY
	if (hr < 0)
	{
		Sys_DirectXFatalError((unsigned long long)va("DirectX didn't create a %i-byte dynamic vertex buffer: %s\n",
			sizeInBytes, R_ErrorDescription(hr)));
	}
	return nullptr;
}

// Store 1401C1FE0  gfx_d3d/r_buffers.cpp (PC)
// A write-only 16-bit index buffer, locked whole for filling; null when it can't be made or locked (a buffer made
// but not locked is released).
void *sub_1401C1FE0(IDirect3DIndexBuffer9 **ib, int sizeInBytes)
{
	if (!r_loadForRenderer->current.enabled)
		return nullptr;
	if (R_Device()->lpVtbl->CreateIndexBuffer(R_Device(), sizeInBytes, 8, 0x65, 0, ib, nullptr) < 0)  // WRITEONLY, D3DFMT_INDEX16
		return nullptr;
	void *data;
	IDirect3DBufferVtbl *vtbl = *(IDirect3DBufferVtbl **)*ib;
	if (vtbl->Lock(*ib, 0, 0, &data, 0) >= 0)
		return data;
	((long(__stdcall *)(void *))vtbl->resourceMethods[2])(*ib);  // Release
	return nullptr;
}

// Store 1401C2070  gfx_d3d/r_buffers.cpp (PC)
// A write-only vertex buffer in the default pool, locked whole for filling; failing to make or lock it is fatal.
void *R_AllocStaticVertexBuffer(IDirect3DVertexBuffer9 **vb, int sizeInBytes)
{
	if (!r_loadForRenderer->current.enabled)
		return nullptr;
	long hr = R_Device()->lpVtbl->CreateVertexBuffer(R_Device(), sizeInBytes, 8, 0, 0, vb, nullptr);  // WRITEONLY
	if (hr < 0)
	{
		Sys_DirectXFatalError((unsigned long long)va("DirectX didn't create a %i-byte vertex buffer: %s\n", sizeInBytes,
			R_ErrorDescription(hr)));
	}
	void *data;
	IDirect3DBufferVtbl *vtbl = *(IDirect3DBufferVtbl **)*vb;
	hr = vtbl->Lock(*vb, 0, 0, &data, 0);
	if (hr < 0)
	{
		Sys_DirectXFatalError((unsigned long long)va("DirectX didn't lock a vertex buffer: %s\n", R_ErrorDescription(hr)));
	}
	return data;
}

// Store 1401C2AA0  gfx_d3d/r_buffers.cpp (PC: R_InitDynamicVertexBufferState, R_AllocDynamicVertexBuffer inlined)
void R_InitDynamicVertexBufferState(GfxDynamicBuffer *vb, int bytes)
{
	vb->total = bytes;
	vb->used = 0;
	if (r_loadForRenderer->current.enabled)
	{
		long hr = R_Device()->lpVtbl->CreateVertexBuffer(R_Device(), bytes, 0x208, 0, 0,
			(IDirect3DVertexBuffer9 **)&vb->buffer, nullptr);
		if (hr < 0)
			Sys_DirectXFatalError((unsigned long long)va("DirectX didn't create a %i-byte dynamic vertex buffer: %s\n",
				bytes, R_ErrorDescription(hr)));
	}
	vb->verts = nullptr;
}

// Creates a write-only dynamic 16-bit index buffer; failing is fatal (R_AllocDynamicIndexBuffer).
static inline void R_AllocDynamicIndexBuffer(void **ib, int bytes)
{
	if (!r_loadForRenderer->current.enabled)
		return;
	long hr = R_Device()->lpVtbl->CreateIndexBuffer(R_Device(), bytes, 0x208, 0x65, 0, (IDirect3DIndexBuffer9 **)ib,
		nullptr);  // DYNAMIC | WRITEONLY, D3DFMT_INDEX16
	if (hr < 0)
		Sys_DirectXFatalError((unsigned long long)va("Couldn't create a %i-byte dynamic index buffer: %s", bytes,
			R_ErrorDescription(hr)));
}

// Store 1401C2140  gfx_d3d/r_buffers.cpp (PC: R_CreateDynamicBuffers)
// The per-frame buffers: 1 MB of dynamic vertices, two 4.5 MB skinned vertex caches, the temporary skinning memory,
// 1M dynamic indices, and three 1.5M-index buffers for pre-tessellated surfaces.
void R_CreateDynamicBuffers()
{
	R_InitDynamicVertexBufferState(&data_14419D190, 0x100000);
	data_14419D1A8 = &data_14419D190;
	for (int i = 0; i < 2; ++i)
		R_InitDynamicVertexBufferState(&data_14419D158[i], 0x480000);
	R_InitTempSkinBuf();
	data_14419D138.used = 0;
	data_14419D138.total = 0x100000;
	R_AllocDynamicIndexBuffer(&data_14419D138.buffer, 0x200000);
	data_14419D150 = &data_14419D138;
	for (GfxDynamicBuffer *ib = data_14419D0F8; ib != data_14419D0F8 + 2; ++ib)
	{
		ib->used = 0;
		ib->total = 0x180000;
		R_AllocDynamicIndexBuffer(&ib->buffer, 0x300000);
	}
	data_14419D128 = data_14419D0F8;
	data_14419D130 = 0;
}

struct GfxParticleCloudVertex
{
	float xyz[3];
	float texCoord[2];
};
static_assert(sizeof(GfxParticleCloudVertex) == 0x14, "particle cloud vertex (Store)");

// Store 1401C2BA0  gfx_d3d/r_buffers.cpp (PC only)
// qsort's comparison for a cloud's particles: the nearer to the centre first.
int sub_1401C2BA0(const void *a, const void *b)
{
	const float *p = (const float *)a;
	const float *q = (const float *)b;
	float lengthSqP = p[0] * p[0] + p[1] * p[1] + p[2] * p[2];
	float lengthSqQ = q[0] * q[0] + q[1] * q[1] + q[2] * q[2];
	if (lengthSqQ > lengthSqP)
		return -1;
	return lengthSqP == lengthSqQ ? 0 : 1;
}

// Store 1401C22D0  gfx_d3d/r_buffers.cpp:641 (the PC version)
// The particle clouds' geometry: 1024 particles spread over a -1..1 cube, one at a random place in each cell of an
// 8 x 8 x 16 grid; as quads (4 vertices, 6 indices each) and as sparks (three quads in a row: 8 vertices, 18 indices).
// The PC sorts both vertex buffers' particles by their distance from the centre. An index buffer that can't be made
// isn't checked for: the first index is then written to address 0.
void R_CreateParticleCloudBuffer()
{
	static const float cloudTexCoords[4][2] = {{0.0f, 0.0f}, {0.0f, 1.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}};
	static const float sparkTexCoords[8][2] = {{0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 0.3333f}, {1.0f, 0.3333f},
		{0.0f, 0.6667f}, {1.0f, 0.6667f}, {0.0f, 1.0f}, {1.0f, 1.0f}};
	static const unsigned short cloudIndices[6] = {0, 1, 2, 2, 1, 3};
	static const unsigned short sparkIndices[18] = {0, 2, 1, 1, 2, 3, 2, 4, 3, 3, 4, 5, 4, 6, 5, 5, 6, 7};

	GfxParticleCloudVertex *cloudVerts =
		(GfxParticleCloudVertex *)R_AllocStaticVertexBuffer(&particleCloudVertexBuffer, 0x14000);
	unsigned short *cloudIndex = (unsigned short *)sub_1401C1FE0(&particleCloudIndexBuffer, 0x3000);
	unsigned short *sparkIndex = (unsigned short *)sub_1401C1FE0(&particleCloudSparkIndexBuffer, 0x9000);
	GfxParticleCloudVertex *sparkVerts =
		(GfxParticleCloudVertex *)R_AllocStaticVertexBuffer(&particleCloudSparkVertexBuffer, 0x28000);
	GfxParticleCloudVertex *cloudVert = cloudVerts;
	GfxParticleCloudVertex *sparkVert = sparkVerts;
	for (int x = 0; x < 8; ++x)
	{
		for (int y = 0; y < 8; ++y)
		{
			for (int z = 0; z < 16; ++z)
			{
				float xyz[3];
				xyz[0] = ((float)rand() / 32767.0f + (float)x) * 0.25f - 1.0f;
				xyz[1] = ((float)rand() / 32767.0f + (float)y) * 0.25f - 1.0f;
				xyz[2] = ((float)rand() / 32767.0f + (float)z) * 0.125f - 1.0f;
				int particle = x * 128 + y * 16 + z;
				for (int i = 0; i < 4; ++i, ++cloudVert)
				{
					cloudVert->xyz[0] = xyz[0];
					cloudVert->xyz[1] = xyz[1];
					cloudVert->xyz[2] = xyz[2];
					cloudVert->texCoord[0] = cloudTexCoords[i][0];
					cloudVert->texCoord[1] = cloudTexCoords[i][1];
				}
				for (int i = 0; i < 6; ++i)
					*cloudIndex++ = (unsigned short)(cloudIndices[i] + particle * 4);
				for (int i = 0; i < 8; ++i, ++sparkVert)
				{
					sparkVert->xyz[0] = xyz[0];
					sparkVert->xyz[1] = xyz[1];
					sparkVert->xyz[2] = xyz[2];
					sparkVert->texCoord[0] = sparkTexCoords[i][0];
					sparkVert->texCoord[1] = sparkTexCoords[i][1];
				}
				for (int i = 0; i < 18; ++i)
					*sparkIndex++ = (unsigned short)(sparkIndices[i] + particle * 8);
			}
		}
	}
	qsort(cloudVerts, 1024, 4 * sizeof(GfxParticleCloudVertex), sub_1401C2BA0);
	qsort(sparkVerts, 1024, 8 * sizeof(GfxParticleCloudVertex), sub_1401C2BA0);
	R_UnlockIndexBuffer(particleCloudIndexBuffer);
	R_UnlockIndexBuffer(particleCloudVertexBuffer);
	R_UnlockIndexBuffer(particleCloudSparkIndexBuffer);
	R_UnlockIndexBuffer(particleCloudSparkVertexBuffer);
}

// Store 140202C50  gfx_d3d (PC only)
// The static model cache's 12 MB of vertices, with the cache emptied.
void sub_140202C50()
{
	R_AllocDynamicVertexBuffer(&data_14419D0F0, 0xC00000);
	sub_140203630(0);
}

// Store 1401C1EE0  gfx_d3d/r_buffers.cpp (PC: Load_VertexBuffer)
// A zone's vertex data as a static vertex buffer; none without data or r_loadForRenderer.
void Load_VertexBuffer(IDirect3DVertexBuffer9 **vb, const void *data, int sizeInBytes)
{
	if (!r_loadForRenderer->current.enabled || !data)
	{
		*vb = nullptr;
		return;
	}
	memcpy(R_AllocStaticVertexBuffer(vb, sizeInBytes), data, sizeInBytes);
	(*(IDirect3DBufferVtbl **)*vb)->Unlock(*vb);
}

// Store 1401C2A50  gfx_d3d/r_buffers.cpp (PC: R_FreeStaticVertexBuffer)
void R_FreeStaticVertexBuffer(IDirect3DVertexBuffer9 *vb)
{
	R_ReleaseAndClear(vb);
}

static inline void R_ReleaseBuffer(void *&buffer)
{
	if (buffer)
		R_ReleaseAndClear(buffer);
}

// Store 1401C2890  gfx_d3d/r_buffers.cpp (PC: R_DestroyDynamicBuffers)
// Releases what R_CreateDynamicBuffers made.
void R_DestroyDynamicBuffers()
{
	sub_1401E8DE0();
	for (int i = 0; i < 2; ++i)
		R_ReleaseBuffer(data_14419D0F8[i].buffer);
	R_ReleaseBuffer(data_14419D138.buffer);
	for (int i = 0; i < 2; ++i)
		R_ReleaseBuffer(data_14419D158[i].buffer);
	R_ReleaseBuffer(data_14419D190.buffer);
	R_ShutdownTempSkinBuf();
}

// Store 1401C2990  gfx_d3d/r_buffers.cpp (PC: R_DestroyParticleCloudBuffer)
void R_DestroyParticleCloudBuffer()
{
	if (particleCloudVertexBuffer)
		R_ReleaseAndClear(particleCloudVertexBuffer);
	if (particleCloudIndexBuffer)
		R_ReleaseAndClear(particleCloudIndexBuffer);
	if (particleCloudSparkVertexBuffer)
		R_ReleaseAndClear(particleCloudSparkVertexBuffer);
	if (particleCloudSparkIndexBuffer)
		R_ReleaseAndClear(particleCloudSparkIndexBuffer);
}

// Store 140202C80  gfx_d3d (PC only)
// Empties the static model cache, when there is one (no model of the world is in it any more), and releases its vertex
// buffer: sub_140202C50's counterpart.
void sub_140202C80(int arg)
{
	if (*(void **)data_1448614A0)
	{
		if (data_144431BB0)
		{
			for (unsigned int i = 0; i < data_144431BB0->smodelCount; ++i)
				memset((void *)data_144431BB0->smodelDrawInsts[i].cacheId, 0, sizeof(data_144431BB0->smodelDrawInsts[i].cacheId));
		}
		sub_140203630(arg);
	}
	if (data_14419D0F0)
		R_ReleaseAndClear(data_14419D0F0);
}
