// gfx_d3d/r_buffers.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_buffers.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_state.h"
#include "qcommon/dvar.h"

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
