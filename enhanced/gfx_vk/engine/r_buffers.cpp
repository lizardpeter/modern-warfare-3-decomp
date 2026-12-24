// Vulkan's versions of gfx_d3d/r_buffers.cpp's functions, and of R_SetIndexData (r_state.cpp): vertex and index buffers
// made, locked and filled (engine.h).

#include <stdlib.h>
#include <string.h>

#include "engine.h"
#include "vk_latch.h"
#include "gfx_d3d/r_buffers.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/rb_backend.h"
#include "qcommon/dvar.h"

// What a failure reports: Vulkan's own reason is in the log (GfxVk_SetError).
static const long D3DERR_OUTOFVIDEOMEMORY = (long)0x8876017C;
static const long D3DERR_INVALIDCALL = (long)0x8876086C;

// For R_AllocDynamicVertexBuffer (Store 1401C1F60). Without r_loadForRenderer (a dedicated server) nothing is made.
extern "C" void *Vk_R_AllocDynamicVertexBuffer(IDirect3DVertexBuffer9 **vb, int sizeInBytes)
{
	if (!r_loadForRenderer->current.enabled)
		return nullptr;
	if (VkGeometryBuffer *buffer = VkGeometryBuffer_Create(sizeInBytes, false, true))
		*vb = (IDirect3DVertexBuffer9 *)buffer;
	else
		Sys_DirectXFatalError((unsigned long long)va("DirectX didn't create a %i-byte dynamic vertex buffer: %s\n",
			sizeInBytes, R_ErrorDescription(D3DERR_OUTOFVIDEOMEMORY)));
	return nullptr;
}

// For sub_1401C1FE0: a static index buffer, locked for filling; null when it can't be made or locked.
extern "C" void *Vk_sub_1401C1FE0(IDirect3DIndexBuffer9 **ib, int sizeInBytes)
{
	if (!r_loadForRenderer->current.enabled)
		return nullptr;
	VkGeometryBuffer *buffer = VkGeometryBuffer_Create(sizeInBytes, true, false);
	if (!buffer)
		return nullptr;
	*ib = (IDirect3DIndexBuffer9 *)buffer;
	void *data = VkGeometryBuffer_Lock(buffer, 0, 0, 0);
	if (!data)
		VkGeometryBuffer_Release(buffer);
	return data;
}

// For R_AllocStaticVertexBuffer (Store 1401C2070): a static vertex buffer, locked for filling.
extern "C" void *Vk_R_AllocStaticVertexBuffer(IDirect3DVertexBuffer9 **vb, int sizeInBytes)
{
	if (!r_loadForRenderer->current.enabled)
		return nullptr;
	VkGeometryBuffer *buffer = VkGeometryBuffer_Create(sizeInBytes, false, false);
	if (!buffer)
	{
		// ends the game: there is nothing to lock after it
		Sys_DirectXFatalError((unsigned long long)va("DirectX didn't create a %i-byte vertex buffer: %s\n", sizeInBytes,
			R_ErrorDescription(D3DERR_OUTOFVIDEOMEMORY)));
		return nullptr;
	}
	*vb = (IDirect3DVertexBuffer9 *)buffer;
	void *data = VkGeometryBuffer_Lock(buffer, 0, 0, 0);
	if (!data)
		Sys_DirectXFatalError((unsigned long long)va("DirectX didn't lock a vertex buffer: %s\n",
			R_ErrorDescription(D3DERR_OUTOFVIDEOMEMORY)));
	return data;
}

// For 1401C1EE0 (its string: Load_VertexBuffer): a static vertex buffer with the data given, or none without data.
extern "C" void Vk_sub_1401C1EE0(IDirect3DVertexBuffer9 **vb, const void *data, int sizeInBytes)
{
	if (!r_loadForRenderer->current.enabled || !data)
	{
		*vb = nullptr;
		return;
	}
	memcpy(R_AllocStaticVertexBuffer(vb, sizeInBytes), data, sizeInBytes);
	VkGeometryBuffer_Unlock(VkBufferOf(*vb));
}

// Creates a dynamic 16-bit index buffer; failing is fatal.
static void R_AllocDynamicIndexBuffer(void **ib, int bytes)
{
	if (!r_loadForRenderer->current.enabled)
		return;
	if (VkGeometryBuffer *buffer = VkGeometryBuffer_Create(bytes, true, true))
		*ib = buffer;
	else
		Sys_DirectXFatalError((unsigned long long)va("Couldn't create a %i-byte dynamic index buffer: %s", bytes,
			R_ErrorDescription(D3DERR_OUTOFVIDEOMEMORY)));
}

// For R_InitDynamicVertexBufferState (Store 1401C2AA0).
extern "C" void Vk_R_InitDynamicVertexBufferState(GfxDynamicBuffer *vb, int bytes)
{
	vb->total = bytes;
	vb->used = 0;
	Vk_R_AllocDynamicVertexBuffer((IDirect3DVertexBuffer9 **)&vb->buffer, bytes);
	vb->verts = nullptr;
}

// For R_CreateDynamicBuffers (Store 1401C2140): the frame's buffers.
extern "C" void Vk_R_CreateDynamicBuffers()
{
	Vk_R_InitDynamicVertexBufferState(&data_14419D190, 0x100000);
	data_14419D1A8 = &data_14419D190;
	for (int i = 0; i < 2; ++i)
		Vk_R_InitDynamicVertexBufferState(&data_14419D158[i], 0x480000);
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

// For R_LockIndexBuffer (Store 1401C2B50), vertex buffers' too. A lock that fails is fatal.
extern "C" void *Vk_R_LockIndexBuffer(void *buffer, int offset, int bytes, int lockFlags)
{
	void *data = VkGeometryBuffer_Lock((VkGeometryBuffer *)buffer, offset, bytes, lockFlags);
	if (!data)
		Sys_DirectXFatalError(D3DERR_INVALIDCALL);
	return data;
}

// For R_UnlockIndexBuffer (Store 1401C2A40), vertex buffers' too.
extern "C" void Vk_R_UnlockIndexBuffer(void *buffer)
{
	VkGeometryBuffer_Unlock((VkGeometryBuffer *)buffer);
}

// For R_SetIndexData (Store 1401FBBE0): a draw's indices into the dynamic index buffer. The draw takes the index buffer from
// the state (VkDraw_Indexed), so setting it is all there is to SetIndices.
extern "C" int Vk_R_SetIndexData(GfxCmdBufPrimState *state, const unsigned short *indices, int triCount)
{
	vkLatch.still = vkLatch.viewParms && VkLatch_IsWeaponSprite(data_14418F0F8, indices);
	if (data_14419D150->used + triCount * 3 > data_14419D150->total)
		data_14419D150->used = 0;
	if (!data_14419D150->used)
		data_14419D150 = &data_14419D138;
	GfxDynamicBuffer *ib = data_14419D150;
	int baseIndex = ib->used;
	void *buffer = ib->buffer;
	void *data = R_LockIndexBuffer(buffer, ib->used * 2, triCount * 6, ib->used ? 0x1000 : 0x2000);  // NOOVERWRITE : DISCARD
	memcpy(data, indices, triCount * 6);
	R_UnlockIndexBuffer(buffer);
	state->indexBuffer = (IDirect3DIndexBuffer9 *)buffer;
	data_14419D150->used += triCount * 3;
	return baseIndex;
}

struct GfxParticleCloudVertex
{
	float xyz[3];
	float texCoord[2];
};

// For R_CreateParticleCloudBuffer (Store 1401C22D0): 1024 particles over a -1..1 cube, one at a random place in each cell of
// an 8 x 8 x 16 grid, as quads and as sparks (three quads in a row), the vertices sorted by distance from the centre. As
// in the original an index buffer that couldn't be made isn't checked for (bugs.tsv B0036).
extern "C" void Vk_R_CreateParticleCloudBuffer()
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
