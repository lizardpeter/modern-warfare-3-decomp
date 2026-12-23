// gfx_d3d/r_image.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_image.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_buffers.h"
#include "gfx_d3d/r_material.h"
#include "qcommon/dvar.h"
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

// Always in the managed pool.
static inline void Image_Create3DTexture(GfxImage *image, unsigned short width, unsigned short height,
	unsigned short depth, int mipmapCount, int format)
{
	image->width = width;
	image->height = height;
	image->depth = depth;
	image->mapType = 4;  // MAPTYPE_3D
	Sys_TempPriority priority;
	Sys_TempPriorityAtLeastNormalBegin(&priority);
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	long hr = device->lpVtbl->CreateVolumeTexture(device, width, height, depth, mipmapCount, 0, format, 1, &image->texture,
		nullptr);
	Sys_TempPriorityAtLeastNormalEnd(&priority);
	if (hr < 0)
		Com_Error(ERR_DROP, "Create3DTexture( %s, %i, %i, %i, %i, %i ) failed: %08x = %s", image->name, image->width,
			image->height, image->depth, 0, format, hr, R_ErrorDescription(hr));
}

// One level only when the device can't mipmap cubes; always in the managed pool.
static inline void Image_CreateCubeTexture(GfxImage *image, unsigned short edgeLen, int mipmapCount, int format)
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

// Store 1401DB1E0  gfx_d3d/r_image.cpp (PC only)
void Image_CreateCubeTexture_PC(GfxImage *image, unsigned short edgeLen, int mipmapCount, int format)
{
	Image_CreateCubeTexture(image, edgeLen, mipmapCount, format);
}

// Store 1401DAD90  gfx_d3d/r_image.cpp (IW4 PC's Image_AllocProg)
GfxImage *Image_AllocProg(int imageProgType, unsigned char category, unsigned char semantic)
{
	GfxImage *image = &g_imageProgs[imageProgType];
	image->name = g_imageProgNames[imageProgType];
	image->category = category;
	image->semantic = semantic;
	return image;
}

static inline unsigned int R_AtLeast(unsigned int value, unsigned int least)
{
	return value > least ? value : least;
}

// Store 1401DC070  gfx_d3d/r_image_load_common.cpp (PC only)
int Image_CountMipmaps(unsigned int imageFlags, unsigned int width, unsigned int height, unsigned int depth)
{
	if (imageFlags & 2)  // IMAGE_FLAG_NOMIPMAPS
		return 1;
	int mipmapCount = 1;
	for (unsigned int size = 1; size < width || size < height || size < depth; size *= 2)
		++mipmapCount;
	return mipmapCount;
}

// Store 1401DC0A0  gfx_d3d/r_image_load_common.cpp (PC only)
// The bytes one mip level takes in a zone or image file.
unsigned int Image_SourceBytesPerSlice(int format, unsigned int width, unsigned int height, unsigned int depth)
{
	switch (format)
	{
	case 0x15:  // D3DFMT_A8R8G8B8
	case 0x16:  // D3DFMT_X8R8G8B8
	case 0x4B:  // D3DFMT_D24S8
	case 0x70:  // D3DFMT_G16R16F
	case 0x72:  // D3DFMT_R32F
		return width * height * depth * 4;
	case 0x1C:  // D3DFMT_A8
	case 0x32:  // D3DFMT_L8
		return width * height * depth;
	case 0x33:  // D3DFMT_A8L8
	case 0x50:  // D3DFMT_D16
		return width * height * depth * 2;
	case 0x74:  // D3DFMT_A32B32G32R32F
		return width * height * depth * 16;
	case 0x31545844:  // DXT1
		return ((width + 3) >> 2) * ((height + 3) >> 2) * depth * 8;
	case 0x33545844:  // DXT3
	case 0x35545844:  // DXT5
		return ((width + 3) >> 2) * ((height + 3) >> 2) * depth * 16;
	default:
		return 0;
	}
}

// Store 1401DB500  gfx_d3d/r_image.cpp (PC only: IW4 PC's Load_Texture)
// Makes a loaded image's texture (none without r_loadForRenderer). With its pixels in the zone: the texture of its
// type, then every face's mips uploaded. Without: a water image's empty dynamic texture, made smaller by
// r_picmip_water but at least 4 x 4; otherwise the image's file is read now, unless it is delayed.
void Load_Texture(GfxImageLoadDef **loadDef, GfxImage *image)
{
	const GfxImageLoadDef *load = *loadDef;
	image->texture = nullptr;
	if (!r_loadForRenderer->current.enabled)
		return;
	int format = load->format;
	if (!load->resourceSize)
	{
		if (image->category == 5)  // IMG_CATEGORY_WATER
		{
			image->flags &= ~4;
			unsigned int picmip = r_picmip_water->current.integer & 0x1F;
			image->cardMemory = 0;
			image->cardMemory2 = 0;
			Image_Create2DTexture_PC(image, R_AtLeast(image->width >> picmip, 4), R_AtLeast(image->height >> picmip, 4),
				load->levelCount, 0x1000000, format);
		}
		else if (!(image->flags & 4))
		{
			int externalDataSize = image->cardMemory;
			image->cardMemory = 0;
			image->cardMemory2 = 0;
			if (!Image_LoadFromFile(image))
				Com_Error(ERR_DROP, "Couldn't load image '%s'\n", image->name);
			DB_LoadedExternalData(externalDataSize);
		}
		return;
	}
	image->flags &= ~4;
	int faceCount = 1;
	switch (image->mapType)
	{
	case 3:  // MAPTYPE_2D
		Image_Create2DTexture_PC(image, image->width, image->height, load->levelCount, 0, format);
		break;
	case 4:  // MAPTYPE_3D
		Image_Create3DTexture(image, image->width, image->height, image->depth, load->levelCount, format);
		break;
	default:
		Image_CreateCubeTexture(image, image->width, load->levelCount, format);
		faceCount = 6;
		break;
	}
	const unsigned char *data = load->data;
	int mipCount = Image_CountMipmaps(load->flags, image->width, image->height, image->depth);
	for (int faceIndex = 0; faceIndex < faceCount; ++faceIndex)
	{
		int face = faceCount == 1 ? 0 : Image_CubemapFace(faceIndex);
		for (int mipLevel = 0; mipLevel < mipCount; ++mipLevel)
		{
			Image_UploadData(image, format, face, mipLevel, data);
			unsigned int shift = mipLevel & 0x1F;
			data += Image_SourceBytesPerSlice(format, R_AtLeast(image->width >> shift, 1),
				R_AtLeast(image->height >> shift, 1), R_AtLeast(image->depth >> shift, 1));
		}
	}
}
