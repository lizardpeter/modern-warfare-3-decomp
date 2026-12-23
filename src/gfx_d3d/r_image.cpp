// gfx_d3d/r_image.cpp: the Store build's code, as far as it is reconstructed.
#include <string.h>

#include "gfx_d3d/r_image.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_buffers.h"
#include "gfx_d3d/r_material.h"
#include "qcommon/dvar.h"
#include "qcommon/cmd.h"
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

// The flags only pick the pool: a volume texture has no usage.
static inline void Image_Create3DTexture(GfxImage *image, unsigned short width, unsigned short height,
	unsigned short depth, int mipmapCount, unsigned int imageFlags, int format)
{
	image->width = width;
	image->height = height;
	image->depth = depth;
	image->mapType = 4;  // MAPTYPE_3D
	unsigned int pool = Image_GetMemPool(imageFlags, Image_GetUsage(imageFlags, format));
	Sys_TempPriority priority;
	Sys_TempPriorityAtLeastNormalBegin(&priority);
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	long hr = device->lpVtbl->CreateVolumeTexture(device, width, height, depth, mipmapCount, 0, format, pool,
		&image->texture, nullptr);
	Sys_TempPriorityAtLeastNormalEnd(&priority);
	if (hr < 0)
		Com_Error(ERR_DROP, "Create3DTexture( %s, %i, %i, %i, %i, %i ) failed: %08x = %s", image->name, image->width,
			image->height, image->depth, 0, format, hr, R_ErrorDescription(hr));
}

// Store 1401DB090  gfx_d3d/r_image.cpp (PC only)
void Image_Create3DTexture_PC(GfxImage *image, unsigned short width, unsigned short height, unsigned short depth,
	int mipmapCount, unsigned int imageFlags, int format)
{
	Image_Create3DTexture(image, width, height, depth, mipmapCount, imageFlags, format);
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
		Image_Create3DTexture(image, image->width, image->height, image->depth, load->levelCount, 0, format);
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

// Store 1401DC4E0  gfx_d3d/r_image_load_common.cpp (IW4 PC: Image_Upload2D_CopyDataBlock_PC)
// One slice's rows (of 4 x 4 blocks for DXT) to where the rows are dstPitch apart. A format it doesn't know is left out.
void Image_Upload2D_CopyDataBlock_PC(int width, int height, const unsigned char *src, int format, int dstPitch,
	unsigned char *dst)
{
	int srcStride;
	int rowsPerBlock = 1;
	switch (format)
	{
	case 0x15:  // D3DFMT_A8R8G8B8
	case 0x16:  // D3DFMT_X8R8G8B8
	case 0x72:  // D3DFMT_R32F
		srcStride = width * 4;
		break;
	case 0x1C:  // D3DFMT_A8
	case 0x32:  // D3DFMT_L8
		srcStride = width;
		break;
	case 0x33:  // D3DFMT_A8L8
		srcStride = width * 2;
		break;
	case 0x74:  // D3DFMT_A32B32G32R32F
		srcStride = width * 16;
		break;
	case 0x31545844:  // DXT1
		srcStride = ((width + 3) >> 2) * 8;
		rowsPerBlock = 4;
		break;
	case 0x33545844:  // DXT3
	case 0x35545844:  // DXT5
		srcStride = ((width + 3) >> 2) * 16;
		rowsPerBlock = 4;
		break;
	default:
		return;
	}
	if (dstPitch == srcStride)
	{
		memcpy(dst, src, ((height - 1) / rowsPerBlock + 1) * srcStride);
		return;
	}
	for (int y = 0; y < height; y += rowsPerBlock)
	{
		memcpy(dst, src, srcStride);
		dst += dstPitch;
		src += srcStride;
	}
}

// Store 1401DC600  gfx_d3d/r_image_load_common.cpp (IW4 PC: Image_Upload3D_CopyData_PC)
// A volume's mip level, slice by slice. X8R8G8B8 slices are taken as 3 bytes a pixel though the rows copied are 4
// (bugs.tsv B0037).
void Image_Upload3D_CopyData_PC(const GfxImage *image, int format, unsigned int mipLevel, const unsigned char *src)
{
	unsigned int shift = mipLevel & 0x1F;
	unsigned int width = R_AtLeast(image->width >> shift, 1);
	unsigned int height = R_AtLeast(image->height >> shift, 1);
	unsigned int depth = R_AtLeast(image->depth >> shift, 1);
	int srcSlicePitch;
	switch (format)
	{
	case 0x15:  // D3DFMT_A8R8G8B8
	case 0x4B:  // D3DFMT_D24S8
	case 0x72:  // D3DFMT_R32F
		srcSlicePitch = height * width * 4;
		break;
	case 0x16:  // D3DFMT_X8R8G8B8
		srcSlicePitch = height * width * 3;
		break;
	case 0x1C:  // D3DFMT_A8
	case 0x32:  // D3DFMT_L8
		srcSlicePitch = height * width;
		break;
	case 0x33:  // D3DFMT_A8L8
	case 0x50:  // D3DFMT_D16
		srcSlicePitch = height * width * 2;
		break;
	case 0x74:  // D3DFMT_A32B32G32R32F
		srcSlicePitch = height * width * 16;
		break;
	case 0x31545844:  // DXT1
		srcSlicePitch = ((height + 3) >> 2) * ((width + 3) >> 2) * 8;
		break;
	case 0x33545844:  // DXT3
	case 0x35545844:  // DXT5
		srcSlicePitch = ((height + 3) >> 2) * ((width + 3) >> 2) * 16;
		break;
	default:
		srcSlicePitch = 0;
		break;
	}
	D3DLOCKED_BOX lockedBox;
	(*(IDirect3DVolumeTexture9Vtbl **)image->texture)->LockBox(image->texture, mipLevel, &lockedBox, nullptr, 0);
	unsigned char *dst = (unsigned char *)lockedBox.pBits;
	for (unsigned int slice = 0; slice < depth; ++slice)
	{
		Image_Upload2D_CopyDataBlock_PC(width, height, src, format, lockedBox.RowPitch, dst);
		src += srcSlicePitch;
		dst += lockedBox.SlicePitch;
	}
	(*(IDirect3DVolumeTexture9Vtbl **)image->texture)->UnlockBox(image->texture, mipLevel);
}

// Store 1401DC7F0  gfx_d3d/r_image_load_common.cpp:957 (the PC version)
// A mip level's pixels into the image's texture (one face's for a cube; its smaller mips only if the device has them).
void Image_UploadData(const GfxImage *image, int format, int face, unsigned int mipLevel, const unsigned char *src)
{
	if (image->mapType == 5 && mipLevel && !data_14442F436)  // MAPTYPE_CUBE
		return;
	if (image->mapType == 4)  // MAPTYPE_3D
	{
		Image_Upload3D_CopyData_PC(image, format, mipLevel, src);
		return;
	}
	unsigned int shift = mipLevel & 0x1F;
	unsigned int width = R_AtLeast(image->width >> shift, 1);
	unsigned int height = R_AtLeast(image->height >> shift, 1);
	D3DLOCKED_RECT lockedRect;
	if (image->mapType == 3)  // MAPTYPE_2D
	{
		(*(IDirect3DTexture9Vtbl **)image->texture)->LockRect(image->texture, mipLevel, &lockedRect, nullptr, 0);
		Image_Upload2D_CopyDataBlock_PC(width, height, src, format, lockedRect.Pitch, (unsigned char *)lockedRect.pBits);
		(*(IDirect3DTexture9Vtbl **)image->texture)->UnlockRect(image->texture, mipLevel);
	}
	else
	{
		(*(IDirect3DCubeTexture9Vtbl **)image->texture)->LockRect(image->texture, face, mipLevel, &lockedRect, nullptr, 0);
		Image_Upload2D_CopyDataBlock_PC(width, height, src, format, lockedRect.Pitch, (unsigned char *)lockedRect.pBits);
		(*(IDirect3DCubeTexture9Vtbl **)image->texture)->UnlockRect(image->texture, face, mipLevel);
	}
}

// Every mip level of an image that size, or its first alone.
static inline int Image_GetCardMemoryAmount(unsigned int imageFlags, int format, unsigned int width, unsigned int height,
	unsigned int depth)
{
	int memory = Image_SourceBytesPerSlice(format, width, height, depth);
	if (!(imageFlags & 2))  // IMAGE_FLAG_NOMIPMAPS
	{
		while (width + height + depth > 3)
		{
			width = R_AtLeast(width >> 1, 1);
			height = R_AtLeast(height >> 1, 1);
			depth = R_AtLeast(depth >> 1, 1);
			memory += Image_SourceBytesPerSlice(format, width, height, depth);
		}
	}
	return (imageFlags & 0x30000) == 0x10000 ? memory * 6 : memory;  // a cube's faces
}

static inline int Image_PicmipSize(int size, int picmip)
{
	int scaled = size >> (picmip & 0x1F);
	return scaled > 1 ? scaled : 1;
}

// Store 1401DC2F0  gfx_d3d/r_image.cpp (PC: Image_TrackTexture)
// What the image takes on the card, for both of its picmip levels.
void Image_TrackTexture(GfxImage *image, unsigned int imageFlags, int format, int width, int height, int depth)
{
	int *cardMemory[2] = { &image->cardMemory, &image->cardMemory2 };
	for (int platform = 0; platform < 2; ++platform)
	{
		int scaledWidth = width, scaledHeight = height, scaledDepth = depth;
		if (!(imageFlags & 1))  // IMAGE_FLAG_NOPICMIP
		{
			int picmip = image->picmip[platform];
			scaledWidth = Image_PicmipSize(width, picmip);
			scaledHeight = Image_PicmipSize(height, picmip);
			scaledDepth = Image_PicmipSize(depth, picmip);
		}
		*cardMemory[platform] = Image_GetCardMemoryAmount(imageFlags, format, scaledWidth, scaledHeight, scaledDepth);
	}
}

// Store 1401DC1E0  gfx_d3d/r_image.cpp (PC: Image_Setup)
// Sizes an image and, with r_loadForRenderer, makes its (empty) texture. The name is unused.
void Image_Setup(GfxImage *image, int width, int height, int depth, unsigned int imageFlags, int format,
	const char *name)
{
	(void)name;
	image->width = width;
	image->height = height;
	image->depth = depth;
	int mipmapCount = imageFlags >> 1 & 1;  // one level with IMAGE_FLAG_NOMIPMAPS, else all of them
	if (!r_loadForRenderer->current.enabled)
		return;
	switch (imageFlags & 0x30000)
	{
	case 0:
		Image_Create2DTexture_PC(image, width, height, mipmapCount, imageFlags, format);
		break;
	case 0x10000:
		Image_CreateCubeTexture_PC(image, width, mipmapCount, format);
		break;
	case 0x20000:
		Image_Create3DTexture_PC(image, width, height, depth, mipmapCount, imageFlags, format);
		break;
	default:
		Image_Create1DTexture_PC(image, width, mipmapCount, imageFlags, format);
		break;
	}
	Image_TrackTexture(image, imageFlags, format, width, height, depth);
	if (imageFlags & 0x10000000)
		image->flags |= 8;
	else
		image->flags &= ~8;
}

// Store 1401DB400  gfx_d3d/r_image.cpp (PC: Image_SetupRenderTarget)
void Image_SetupRenderTarget(GfxImage *image, unsigned short width, unsigned short height, int format, const char *name)
{
	Image_Setup(image, width, height, 1, 0x2000003, format, name);
}

// Store 1401DB3A0  gfx_d3d/r_image.cpp (IW4 PC: Image_Release)
void Image_Release(GfxImage *image)
{
	if (image->texture)
	{
		(*(IUnknownVtbl **)image->texture)->Release(image->texture);
		image->texture = nullptr;
	}
	image->cardMemory = 0;
	image->cardMemory2 = 0;
}

// Store 1401DADC0  gfx_d3d/r_image.cpp (IW4 PC: Image_AssignDefaultTexture)
// A 2D image that couldn't be loaded shares a built-in texture by what it is: a flat normal map, black specular, or
// white. False for other kinds of image, or before there is one.
bool Image_AssignDefaultTexture(GfxImage *image)
{
	if (image->mapType != 3)  // MAPTYPE_2D
		return false;
	const GfxImage *source;
	if (image->semantic == 5)  // TS_NORMAL_MAP
		source = data_144431AB0;
	else if (image->semantic == 8)  // TS_SPECULAR_MAP
		source = data_144431A90;
	else
		source = data_144431A88;
	if (!source || !source->texture)
		return false;
	image->texture = source->texture;
	(*(IUnknownVtbl **)image->texture)->AddRef(image->texture);
	return true;
}

// Store 1401DB440  gfx_d3d/r_image.cpp (IW4 PC: Image_UpdatePicmip)
// Loads a file's image again if the picmip dvars now say another size for it.
void Image_UpdatePicmip(GfxImage *image)
{
	if (image->category != 3 || (image->flags & 2))  // IMG_CATEGORY_LOAD_FROM_FILE; noPicmip
		return;
	unsigned char picmip[2];
	Image_GetPicmip(image, picmip);
	if (image->picmip[0] == picmip[0])
		return;
	Image_Release(image);
	if (!sub_1401DD370(image) && !Image_AssignDefaultTexture(image))
		Com_Error(ERR_FATAL, "failed to load image '%s'", image->name);
}

// Store 1401DB890  gfx_d3d/r_image.cpp (IW4 PC: R_DelayLoadImage)
// Loads an image a zone left for later (delayLoadPixels), or gives it a default texture. While the device is lost
// nothing is loaded; a load that failed on a working device ends the game (ERR_DROP).
void R_DelayLoadImage(GfxImage *image)
{
	int externalDataSize = image->cardMemory;
	image->cardMemory = 0;
	image->cardMemory2 = 0;
	if (r_loadForRenderer->current.enabled && !dx.deviceLost)
	{
		if (!Image_LoadFromFile(image))
			Image_AssignDefaultTexture(image);
		if (!image->texture)
		{
			IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
			long hr = device->lpVtbl->TestCooperativeLevel(device);
			if (hr != (long)0x88760868 && hr != (long)0x88760869)  // D3DERR_DEVICELOST, D3DERR_DEVICENOTRESET
				Com_Error(ERR_DROP, "Couldn't load image '%s'\n", image->name);
		}
	}
	DB_LoadedExternalData(externalDataSize);
}

// Store 1401DB920  gfx_d3d/r_image.cpp (PC; the callback of the images' release before a device reset, 1401DBE30)
// Releases an image whose texture a device reset loses: render targets and the like, by their category.
void R_ReleaseLostImage(GfxImage *image)
{
	if (image->category >= 5)  // IMG_CATEGORY_WATER, IMG_CATEGORY_RENDERTARGET
		Image_Release(image);
}

// Store 1401DB950  gfx_d3d/r_image.cpp (R_ImageList_f)
// The `imagelist` command: with "all", the renderer's own images too. The Store build sorts the images and asks each
// texture for its size, but the printing is compiled out.
void R_ImageList_f()
{
	ImageList imageList;
	imageList.count = 0;
	if (cmd_args.argc[cmd_args.nesting] == 2 && !I_stricmp(cmd_args.argv[cmd_args.nesting][1], "all"))
	{
		DB_EnumXAssets_FastFile(10, R_GetImageList, &imageList, true);  // ASSET_TYPE_IMAGE
		for (unsigned int i = 0; i < 16; ++i)
		{
			if (imageList.count >= 0x2000)
				break;
			if (g_imageProgs[i].mapType)
				imageList.image[imageList.count++] = &g_imageProgs[i];
		}
	}
	else
	{
		DB_EnumXAssets_FastFile(10, R_GetImageList, &imageList, true);
	}
	sub_1401DAA50(imageList.image, imageList.image + imageList.count, imageList.count, imagecompare);
	for (unsigned int i = 0; i < imageList.count; ++i)
	{
		const GfxImage *image = imageList.image[i];
		D3DSURFACE_DESC surfaceDesc;
		D3DVOLUME_DESC volumeDesc;
		if (image->mapType == 3 || image->mapType == 5)  // MAPTYPE_2D, MAPTYPE_CUBE
			(*(IDirect3DTexture9Vtbl **)image->texture)->GetLevelDesc(image->texture, 0, &surfaceDesc);
		else if (image->mapType == 4)  // MAPTYPE_3D
			(*(IDirect3DTexture9Vtbl **)image->texture)->GetLevelDesc(image->texture, 0, &volumeDesc);
	}
}
