// gfx_d3d/r_video_convert.cpp: the Store build's code, as far as it is reconstructed (PC only; the original file's name
// isn't known).
#include "gfx_d3d/r_video_convert.h"
#include "gfx_d3d/r_init.h"

#include <string.h>

void *operator new(size_t size);

// Store 14021C3D0  gfx_d3d (PC only)
// Makes what the conversion needs for its video size: the planes, a texture for the frame, a render target, a system
// memory texture to read it back through, a quad (position, texture coordinates), its declaration and the shaders.
// No failure is checked for.
void sub_14021C3D0()
{
	GfxVideoConvert *convert = &data_1448D0E40;
	int height = convert->height;
	int width = convert->width;
	int size = height * width;
	convert->planeY = (unsigned char *)operator new((size_t)(long long)size);
	convert->planeU = (unsigned char *)operator new((size_t)(long long)(size / 4));
	convert->planeV = (unsigned char *)operator new((size_t)(long long)(size / 4));
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	// D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT
	device->lpVtbl->CreateTexture(device, width, height, 1, 1, 0x15, 0, &convert->target, nullptr);
	device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->CreateTexture(device, width, height, 1, 1, 0x15, 0, &convert->source, nullptr);
	device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->CreateTexture(device, width, height, 1, 0, 0x15, 2, &convert->readback, nullptr);  // D3DPOOL_SYSTEMMEM
	device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->CreateVertexBuffer(device, 0x60, 0, 0, 1, &convert->vertexBuffer, nullptr);  // D3DPOOL_MANAGED

	static const float quad[4][6] = {
		{-1.0f, -1.0f, 0.0f, 1.0f, 0.0f, 1.0f},
		{1.0f, -1.0f, 0.0f, 1.0f, 1.0f, 1.0f},
		{1.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f},
		{-1.0f, 1.0f, 0.0f, 1.0f, 0.0f, 0.0f},
	};
	void *vertices;
	(*(IDirect3DBufferVtbl **)convert->vertexBuffer)->Lock(convert->vertexBuffer, 0, 0, &vertices, 0);
	memcpy(vertices, quad, sizeof(quad));
	(*(IDirect3DBufferVtbl **)convert->vertexBuffer)->Unlock(convert->vertexBuffer);

	D3DVERTEXELEMENT9 elements[3] = {
		{0, 0, 3, 0, 0, 0},      // FLOAT4 POSITION
		{0, 0x10, 1, 0, 5, 0},   // FLOAT2 TEXCOORD
		{0xFF, 0, 0x11, 0, 0, 0},  // D3DDECL_END
	};
	device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->CreateVertexDeclaration(device, elements, &convert->vertexDecl);
	device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->CreateVertexShader(device, data_14049DE30, &convert->vertexShader);
	device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->CreatePixelShader(device, data_14049DEE0, &convert->pixelShader);
	convert->inited = true;
}

// Store 14021BF30  gfx_d3d (PC only)
// Converts the back buffer to the YUV planes: scaled into the source texture, drawn through the conversion shader,
// read back, and split up, with each 2 x 2 pixels' quarters of U and V added. The rows are taken to be width * 4
// bytes apart, whatever the lock's pitch. The renderer's state is reset afterwards.
void sub_14021BF30()
{
	GfxVideoConvert *convert = &data_1448D0E40;
	IDirect3DSurface9 *surface;
	(*(IDirect3DTexture9Vtbl **)convert->source)->GetSurfaceLevel(convert->source, 0, &surface);
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->StretchRect(device, gfxRenderTargets[1].color, nullptr, surface, nullptr, 0);  // D3DTEXF_NONE
	(*(IUnknownVtbl **)surface)->Release(surface);

	device->lpVtbl->SetTexture(device, 0, convert->source);
	device->lpVtbl->SetVertexShader(device, convert->vertexShader);
	device->lpVtbl->SetStreamSource(device, 0, convert->vertexBuffer, 0, 0x18);
	device->lpVtbl->SetRenderState(device, D3DRS_ALPHABLENDENABLE, 0);
	device->lpVtbl->SetRenderState(device, D3DRS_SEPARATEALPHABLENDENABLE, 0);
	device->lpVtbl->SetRenderState(device, D3DRS_ALPHATESTENABLE, 0);
	device->lpVtbl->SetRenderState(device, D3DRS_ZENABLE, 0);
	device->lpVtbl->SetRenderState(device, D3DRS_CULLMODE, 1);  // D3DCULL_NONE
	device->lpVtbl->SetRenderState(device, D3DRS_STENCILENABLE, 0);
	device->lpVtbl->SetSamplerState(device, 0, D3DSAMP_ADDRESSU, 3);  // D3DTADDRESS_CLAMP
	device->lpVtbl->SetSamplerState(device, 0, D3DSAMP_ADDRESSV, 3);
	device->lpVtbl->SetVertexDeclaration(device, convert->vertexDecl);
	IDirect3DSurface9 *target;
	(*(IDirect3DTexture9Vtbl **)convert->target)->GetSurfaceLevel(convert->target, 0, &target);
	device->lpVtbl->BeginScene(device);
	device->lpVtbl->SetRenderTarget(device, 0, target);
	device->lpVtbl->SetPixelShader(device, convert->pixelShader);
	device->lpVtbl->DrawPrimitive(device, 6, 0, 2);  // D3DPT_TRIANGLEFAN
	device->lpVtbl->EndScene(device);

	(*(IDirect3DTexture9Vtbl **)convert->readback)->GetSurfaceLevel(convert->readback, 0, &surface);
	device->lpVtbl->GetRenderTargetData(device, target, surface);
	(*(IUnknownVtbl **)target)->Release(target);
	D3DLOCKED_RECT locked;
	(*(IDirect3DSurface9Vtbl **)surface)->LockRect(surface, &locked, nullptr, 0x10);  // D3DLOCK_READONLY
	const unsigned char *pixels = (const unsigned char *)locked.pBits;
	unsigned char *planeY = convert->planeY;
	unsigned char *planeU = convert->planeU;
	unsigned char *planeV = convert->planeV;
	int width = convert->width;
	int height = convert->height;
	for (int y = 0; y < height; y += 2)
	{
		const unsigned char *upper = pixels + (long long)(y * width * 4);
		const unsigned char *lower = pixels + (long long)(y * width * 4 + width * 4);
		unsigned char *upperY = planeY + (long long)(y * width);
		unsigned char *lowerY = planeY + (long long)(y * width + width);
		for (int x = 0; x < width; x += 2)
		{
			upperY[0] = upper[2];
			upperY[1] = upper[6];
			lowerY[0] = lower[2];
			lowerY[1] = lower[6];
			*planeU++ = lower[5] + lower[1] + upper[5] + upper[1];
			*planeV++ = upper[0] + lower[4] + lower[0] + upper[4];
			upper += 8;
			lower += 8;
			upperY += 2;
			lowerY += 2;
		}
	}
	(*(IDirect3DSurface9Vtbl **)surface)->UnlockRect(surface);
	(*(IUnknownVtbl **)surface)->Release(surface);
	R_InitCmdBufState(&gfxCmdBufState);
}

// Store 14021C6D0  (PC only)
// Ends the conversion: its planes and everything sub_14021C3D0 made on the device go.
void sub_14021C6D0()
{
	if (!data_1448D0E40.inited)
		return;
	sub_14043AD38(data_1448D0E40.planeY);
	sub_14043AD38(data_1448D0E40.planeU);
	sub_14043AD38(data_1448D0E40.planeV);
	R_ReleaseAndClear(data_1448D0E40.target);
	R_ReleaseAndClear(data_1448D0E40.source);
	R_ReleaseAndClear(data_1448D0E40.readback);
	R_ReleaseAndClear(data_1448D0E40.pixelShader);
	R_ReleaseAndClear(data_1448D0E40.vertexShader);
	R_ReleaseAndClear(data_1448D0E40.vertexBuffer);
	R_ReleaseAndClear(data_1448D0E40.vertexDecl);
	data_1448D0E40.inited = false;
}
