// gfx_d3d/r_texturemem.cpp: the Store build's code, as far as it is reconstructed (the original file's name isn't known).
#include "gfx_d3d/r_texturemem.h"
#include "gfx_d3d/r_init.h"

#include <string.h>

// IDirectDraw7, by the slots called here (ddraw.h).
struct DDSCAPS2
{
	unsigned int dwCaps;
	unsigned int dwCaps2;
	unsigned int dwCaps3;
	unsigned int dwCaps4;
};
struct IDirectDraw7;
struct IDirectDraw7Vtbl
{
	void *methods0[2];  // QueryInterface, AddRef
	unsigned long(__stdcall *Release)(IDirectDraw7 *ddraw);
	void *methods3[17];
	long(__stdcall *SetCooperativeLevel)(IDirectDraw7 *ddraw, HWND hwnd, unsigned int flags);  // 20
	void *methods21[2];
	long(__stdcall *GetAvailableVidMem)(IDirectDraw7 *ddraw, DDSCAPS2 *caps, unsigned int *total, unsigned int *free);  // 23
};
struct IDirectDraw7
{
	const IDirectDraw7Vtbl *lpVtbl;
};
static_assert(__builtin_offsetof(IDirectDraw7Vtbl, SetCooperativeLevel) == 0xA0, "IDirectDraw7::SetCooperativeLevel");
static_assert(__builtin_offsetof(IDirectDraw7Vtbl, GetAvailableVidMem) == 0xB8, "IDirectDraw7::GetAvailableVidMem");
typedef long(__stdcall *DirectDrawCreateExFn)(GUID *guid, IDirectDraw7 **ddraw, const void *iid, void *outer);
typedef int(__stdcall *DDEnumCallbackExA)(GUID *guid, char *description, char *name, void *context, HMONITOR monitor);
typedef long(__stdcall *DirectDrawEnumerateExAFn)(DDEnumCallbackExA callback, void *context, unsigned int flags);

static inline long R_GetTotalVidMem(IDirectDraw7 *ddraw, unsigned int capsBits, unsigned int *total)
{
	DDSCAPS2 caps;
	unsigned int freeMemory;
	memset(&caps, 0, sizeof(caps));
	caps.dwCaps = capsBits;
	return ddraw->lpVtbl->GetAvailableVidMem(ddraw, &caps, total, &freeMemory);
}

// Store 140208C30  gfx_d3d (PC)
// A DirectDraw device's local video memory in bytes; 0 if it can't be asked.
unsigned int sub_140208C30(GUID *guid)
{
	DirectDrawCreateExFn directDrawCreateEx = (DirectDrawCreateExFn)GetProcAddress(data_144861C38, "DirectDrawCreateEx");
	IDirectDraw7 *ddraw;
	if (directDrawCreateEx(guid, &ddraw, data_140499B70, nullptr) < 0)
		return 0;
	unsigned int total;
	long hr = R_GetTotalVidMem(ddraw, 0x10000000, &total);  // DDSCAPS_LOCALVIDMEM
	ddraw->lpVtbl->Release(ddraw);
	return hr < 0 ? 0 : total;
}

// Store 140208AF0  gfx_d3d (PC)
// The same for old drivers: with a small full-screen window of its own holding the device, all of its video memory.
unsigned int sub_140208AF0(GUID *guid, const char *name)
{
	(void)name;
	DirectDrawCreateExFn directDrawCreateEx = (DirectDrawCreateExFn)GetProcAddress(data_144861C38, "DirectDrawCreateEx");
	IDirectDraw7 *ddraw;
	if (directDrawCreateEx(guid, &ddraw, data_140499B70, nullptr) < 0)
		return 0;
	HWND hwnd = CreateWindowExA(0, "static", "dummy", 0, 0, 0, 1, 1, nullptr, nullptr, GetModuleHandleA(nullptr), nullptr);
	if (!hwnd)
	{
		ddraw->lpVtbl->Release(ddraw);
		return 0;
	}
	if (ddraw->lpVtbl->SetCooperativeLevel(ddraw, hwnd, 0x11) < 0)  // DDSCL_FULLSCREEN | DDSCL_EXCLUSIVE
	{
		DestroyWindow(hwnd);
		ddraw->lpVtbl->Release(ddraw);
		return 0;
	}
	unsigned int total;
	long hr = R_GetTotalVidMem(ddraw, 0x4000, &total);  // DDSCAPS_VIDEOMEMORY
	DestroyWindow(hwnd);
	ddraw->lpVtbl->Release(ddraw);
	return hr < 0 ? 0 : total;
}

// Store 140208910  gfx_d3d (PC)
// DirectDrawEnumerateExA's callback: the most local video memory of the devices without a monitor of their own.
int __stdcall sub_140208910(GUID *guid, char *description, char *name, void *context, HMONITOR monitor)
{
	(void)description;
	(void)name;
	if (!monitor)
	{
		unsigned int bytes = sub_140208C30(guid);
		if (*(unsigned int *)context < bytes)
			*(unsigned int *)context = bytes;
	}
	return 1;
}

// Store 140208940  gfx_d3d (PC)
int __stdcall sub_140208940(GUID *guid, char *description, char *name, void *context, HMONITOR monitor)
{
	(void)name;
	(void)monitor;
	unsigned int bytes = sub_140208AF0(guid, description);
	if (*(unsigned int *)context < bytes)
		*(unsigned int *)context = bytes;
	return 1;
}

// Store 140208960  gfx_d3d (IW4 PC: R_AvailableTextureMemory)
// The texture memory in megabytes: what Direct3D says it has left, or, when that is more, what DirectDraw says the card
// has (rounded up to a power of two, or down when that is more than 32 MB further), less 16.
unsigned int R_AvailableTextureMemory()
{
	IDirect3DDevice9 *device;
	data_144861C38 = LoadLibraryA("ddraw.dll");
	if (!data_144861C38)
	{
		device = (IDirect3DDevice9 *)dx.device;
		return device->lpVtbl->GetAvailableTextureMem(device) >> 20;
	}
	DirectDrawCreateExFn directDrawCreateEx = (DirectDrawCreateExFn)GetProcAddress(data_144861C38, "DirectDrawCreateEx");
	unsigned int bytes = 0;
	IDirectDraw7 *ddraw;
	if (directDrawCreateEx(nullptr, &ddraw, data_140499B70, nullptr) >= 0)
	{
		unsigned int total;
		long hr = R_GetTotalVidMem(ddraw, 0x10000000, &total);  // DDSCAPS_LOCALVIDMEM
		ddraw->lpVtbl->Release(ddraw);
		if (hr >= 0)
			bytes = total;
	}
	if (!bytes)
	{
		DirectDrawEnumerateExAFn enumerate =
			(DirectDrawEnumerateExAFn)GetProcAddress(data_144861C38, "DirectDrawEnumerateExA");
		enumerate(sub_140208910, &bytes, 0);
		if (!bytes)
			bytes = sub_140208AF0(nullptr, "NULL device");
		if (!bytes)
			enumerate(sub_140208940, &bytes, 0);
	}
	unsigned int cardMegabytes = 0;
	if (bytes)
	{
		unsigned int megabytes = ((bytes - 1) >> 20) + 1;
		unsigned int rounded = 1;
		while (rounded < megabytes)
			rounded *= 2;
		cardMegabytes = rounded - megabytes > 32 ? rounded >> 1 : rounded;
	}
	FreeLibrary(data_144861C38);
	data_144861C38 = nullptr;
	device = (IDirect3DDevice9 *)dx.device;
	unsigned int textureMegabytes = device->lpVtbl->GetAvailableTextureMem(device) >> 20;
	if (cardMegabytes && cardMegabytes < textureMegabytes)
		return cardMegabytes - 16;
	return textureMegabytes;
}

// Store 1402088E0  gfx_d3d (PC)
// R_AvailableTextureMemory, never less than it said before (textures loaded meanwhile take from what is left).
unsigned int sub_1402088E0()
{
	unsigned int megabytes = R_AvailableTextureMemory();
	if (data_144861C30 < megabytes)
		data_144861C30 = megabytes;
	return data_144861C30;
}
