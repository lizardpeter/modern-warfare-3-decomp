// gfx_d3d/r_image.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_image.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_buffers.h"
#include "gfx_d3d/r_material.h"
#include "universal/q_shared.h"

// A texture's D3DUSAGE from its image flags: a render target (a depth-stencil for D24S8, D24X8 and D16), else
// dynamic or nothing.
static inline unsigned int Image_GetUsage(unsigned int imageFlags, int format)
{
	if (imageFlags & 0x2000000)
	{
		switch (format)
		{
		case 0x4B:  // D3DFMT_D24S8
		case 0x4D:  // D3DFMT_D24X8
		case 0x50:  // D3DFMT_D16
			return 2;  // D3DUSAGE_DEPTHSTENCIL
		default:
			return 1;  // D3DUSAGE_RENDERTARGET
		}
	}
	return imageFlags >> 15 & 0x200;  // D3DUSAGE_DYNAMIC
}

// D3DPOOL_SYSTEMMEM when asked for, managed for a plain texture, otherwise the default pool.
static inline unsigned int Image_GetMemPool(unsigned int imageFlags, unsigned int usage)
{
	return imageFlags & 0x4000000 ? 2 : usage == 0;
}

// Store 1401DAE20  gfx_d3d/r_image.cpp (PC only)
void Image_Create1DTexture_PC(GfxImage *image, unsigned short width, int mipmapCount, unsigned int imageFlags,
	int format)
{
	image->width = width;
	image->height = 1;
	image->depth = 1;
	image->mapType = 2;  // MAPTYPE_1D
	unsigned int usage = Image_GetUsage(imageFlags, format);
	unsigned int pool = Image_GetMemPool(imageFlags, usage);
	Sys_TempPriority priority;
	Sys_TempPriorityAtLeastNormalBegin(&priority);
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	long hr = device->lpVtbl->CreateTexture(device, width, 1, mipmapCount, usage, format, pool, &image->texture, nullptr);
	Sys_TempPriorityAtLeastNormalEnd(&priority);
	if (hr < 0)
		Com_Error(ERR_DROP, "Create1DTexture( %s, %i, %i, %i ) failed: %08x = %s", image->name, image->width, 0, format, hr,
			R_ErrorDescription(hr));
}

// Store 1401DAF50  gfx_d3d/r_image.cpp (PC only)
void Image_Create2DTexture_PC(GfxImage *image, unsigned short width, unsigned short height, int mipmapCount,
	unsigned int imageFlags, int format)
{
	image->width = width;
	image->height = height;
	image->depth = 1;
	image->mapType = 3;  // MAPTYPE_2D
	unsigned int usage = Image_GetUsage(imageFlags, format);
	unsigned int pool = Image_GetMemPool(imageFlags, usage);
	Sys_TempPriority priority;
	Sys_TempPriorityAtLeastNormalBegin(&priority);
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	long hr = device->lpVtbl->CreateTexture(device, width, height, mipmapCount, usage, format, pool, &image->texture,
		nullptr);
	Sys_TempPriorityAtLeastNormalEnd(&priority);
	if (hr < 0)
		Com_Error(ERR_DROP, "Create2DTexture( %s, %i, %i, %i, %i ) failed: %08x = %s", image->name, image->width,
			image->height, 0, format, hr, R_ErrorDescription(hr));
}

// Store 1401DB1E0  gfx_d3d/r_image.cpp (PC only)
// One level only when the device can't mipmap cubes; always in the managed pool.
void Image_CreateCubeTexture_PC(GfxImage *image, unsigned short edgeLen, int mipmapCount, int format)
{
	image->width = edgeLen;
	image->height = edgeLen;
	image->depth = 1;
	image->mapType = 5;  // MAPTYPE_CUBE
	if (!data_14442F436)
		mipmapCount = 1;
	Sys_TempPriority priority;
	Sys_TempPriorityAtLeastNormalBegin(&priority);
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	long hr = device->lpVtbl->CreateCubeTexture(device, edgeLen, mipmapCount, 0, format, 1, &image->texture, nullptr);
	Sys_TempPriorityAtLeastNormalEnd(&priority);
	if (hr < 0)
		Com_Error(ERR_DROP, "CreateCubeTexture ( %s, %i, %i, %i ) failed: %08x = %s", image->name, image->width, mipmapCount,
			format, hr, R_ErrorDescription(hr));
}
