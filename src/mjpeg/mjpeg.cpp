// mjpeg/mjpeg.cpp: the Store build's code, as far as it is reconstructed: the frames a high resolution screenshot is made
// of, handed to the encoder's thread.
#include <windows.h>

#include "gfx_d3d/d3d9_device.h"
#include "gfx_d3d/rb_backend.h"

// Store 140217320  mjpeg/mjpeg.cpp (PC)
// Reads a drawn frame back and lets the encoder's thread have it: resolved first if it is multisampled, then copied into
// a system memory surface that stays locked until the thread is done. The surfaces are made with the first frame. The
// rows' length (LockRect's pitch) isn't handed on.
void sub_140217320(IDirect3DDevice9 *device, IDirect3DSurface9 *surface)
{
	D3DSURFACE_DESC desc;
	if (!data_1448CD4E0)
	{
		(*(IDirect3DSurface9Vtbl **)surface)->GetDesc(surface, &desc);
		device->lpVtbl->CreateOffscreenPlainSurface(device, desc.Width, desc.Height, desc.Format, 2, &data_1448CD4E0,
			nullptr);  // D3DPOOL_SYSTEMMEM
		device->lpVtbl->CreateRenderTarget(device, desc.Width, desc.Height, desc.Format, 0, 0, 0, &data_1448CD4E8, nullptr);
	}
	D3DSURFACE_DESC surfaceDesc;
	(*(IDirect3DSurface9Vtbl **)surface)->GetDesc(surface, &surfaceDesc);
	if (surfaceDesc.MultiSampleType)
	{
		if (device->lpVtbl->StretchRect(device, surface, nullptr, data_1448CD4E8, nullptr, 0) < 0)  // D3DTEXF_NONE
			return;
		surface = data_1448CD4E8;
	}
	device->lpVtbl->GetRenderTargetData(device, surface, data_1448CD4E0);
	IDirect3DSurface9 *frame = data_1448CD4E0;
	D3DLOCKED_RECT locked;
	(*(IDirect3DSurface9Vtbl **)frame)->LockRect(frame, &locked, nullptr, 0x10);  // D3DLOCK_READONLY
	data_1448CD4F8 = locked.pBits;
	ReleaseSemaphore((HANDLE)data_1448CD4D0, 1, nullptr);
	WaitForSingleObject((HANDLE)data_1448CD4D8, 0xFFFFFFFF);
	(*(IDirect3DSurface9Vtbl **)frame)->UnlockRect(frame);
}

// Store 140217490  mjpeg/mjpeg.cpp (PC)
bool sub_140217490()
{
	return data_1448CD4E0 != nullptr;
}

// Store 1402174A0  mjpeg/mjpeg.cpp (PC)
void sub_1402174A0()
{
	(*(IUnknownVtbl **)data_1448CD4E0)->Release(data_1448CD4E0);
	data_1448CD4E0 = nullptr;
	(*(IUnknownVtbl **)data_1448CD4E8)->Release(data_1448CD4E8);
	data_1448CD4E8 = nullptr;
}
