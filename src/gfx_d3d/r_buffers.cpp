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
