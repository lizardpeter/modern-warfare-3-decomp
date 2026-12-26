// Vulkan's versions of gfx_d3d/r_image.cpp's, r_model_lighting.cpp's and r_rendertarget.cpp's functions that make and fill
// textures (engine.h). What they leave in the engine's structures is what the originals leave.

#include "engine.h"
#include "vk_light_volume.h"
#include "gfx_d3d/r_buffers.h"
#include "gfx_d3d/r_image.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_material.h"
#include "gfx_d3d/r_model_lighting.h"
#include "gfx_d3d/r_rendertarget.h"
#include "qcommon/dvar.h"
#include "universal/q_shared.h"

bool Dvar_GetBool(const char *dvarName);

// What a creation that fails reports: Vulkan's own reason is in the log (GfxVk_SetError).
static const long D3DERR_OUTOFVIDEOMEMORY = (long)0x8876017C;

// D3DUSAGE from the image flags: a render target (a depth-stencil for D24S8, D24X8 and D16), else dynamic or nothing.
static unsigned int Image_GetUsage(unsigned int imageFlags, int format)
{
	if (imageFlags & 0x2000000)
		return format == 0x4B || format == 0x4D || format == 0x50 ? 2 : 1;
	return imageFlags >> 15 & 0x200;
}

// D3DPOOL_SYSTEMMEM when asked for, managed for a plain texture, otherwise the default pool.
static unsigned int Image_GetMemPool(unsigned int imageFlags, unsigned int usage)
{
	return imageFlags & 0x4000000 ? 2 : usage == 0;
}

// Whether shaders read the image as sRGB is the sampler's state in Direct3D (R_SetSampler, from the same flag) and the
// texture's view here. Success leaves the texture in the image, failure leaves the image as it is.
static bool Image_CreateTexture(GfxImage *image, VkTextureParms *parms)
{
	parms->srgbReads = image->flags & 1;
	Sys_TempPriority priority;
	Sys_TempPriorityAtLeastNormalBegin(&priority);
	VkTexture *texture = VkTexture_Create(parms);
	if (texture)
		image->texture = (IDirect3DBaseTexture9 *)texture;
	Sys_TempPriorityAtLeastNormalEnd(&priority);
	return texture != nullptr;
}

// For Image_Create1DTexture_PC (Store 1401DAE20).
extern "C" void Vk_Image_Create1DTexture_PC(GfxImage *image, unsigned short width, int mipmapCount, unsigned int imageFlags,
	int format)
{
	image->width = width;
	image->height = 1;
	image->depth = 1;
	image->mapType = 2;  // MAPTYPE_1D
	VkTextureParms parms = {};
	parms.width = width;
	parms.height = parms.depth = 1;
	parms.levels = mipmapCount;
	parms.usage = Image_GetUsage(imageFlags, format);
	parms.pool = Image_GetMemPool(imageFlags, parms.usage);
	parms.d3dFormat = format;
	if (!Image_CreateTexture(image, &parms))
		Com_Error(ERR_DROP, "Create1DTexture( %s, %i, %i, %i ) failed: %08x = %s", image->name, image->width, 0, format,
			D3DERR_OUTOFVIDEOMEMORY, R_ErrorDescription(D3DERR_OUTOFVIDEOMEMORY));
}

// For Image_Create2DTexture_PC (Store 1401DAF50).
extern "C" void Vk_Image_Create2DTexture_PC(GfxImage *image, unsigned short width, unsigned short height, int mipmapCount,
	unsigned int imageFlags, int format)
{
	image->width = width;
	image->height = height;
	image->depth = 1;
	image->mapType = 3;  // MAPTYPE_2D
	VkTextureParms parms = {};
	parms.width = width;
	parms.height = height;
	parms.depth = 1;
	parms.levels = mipmapCount;
	parms.usage = Image_GetUsage(imageFlags, format);
	parms.pool = Image_GetMemPool(imageFlags, parms.usage);
	parms.d3dFormat = format;
	if (!Image_CreateTexture(image, &parms))
		Com_Error(ERR_DROP, "Create2DTexture( %s, %i, %i, %i, %i ) failed: %08x = %s", image->name, image->width,
			image->height, 0, format, D3DERR_OUTOFVIDEOMEMORY, R_ErrorDescription(D3DERR_OUTOFVIDEOMEMORY));
}

// For Image_Create3DTexture_PC (Store 1401DB090). The flags only pick the pool: a volume texture has no usage.
extern "C" void Vk_Image_Create3DTexture_PC(GfxImage *image, unsigned short width, unsigned short height,
	unsigned short depth, int mipmapCount, unsigned int imageFlags, int format)
{
	image->width = width;
	image->height = height;
	image->depth = depth;
	image->mapType = 4;  // MAPTYPE_3D
	VkTextureParms parms = {};
	parms.width = width;
	parms.height = height;
	parms.depth = depth;
	parms.levels = mipmapCount;
	parms.pool = Image_GetMemPool(imageFlags, Image_GetUsage(imageFlags, format));
	parms.d3dFormat = format;
	parms.volume = true;
	if (!Image_CreateTexture(image, &parms))
		Com_Error(ERR_DROP, "Create3DTexture( %s, %i, %i, %i, %i, %i ) failed: %08x = %s", image->name, image->width,
			image->height, image->depth, 0, format, D3DERR_OUTOFVIDEOMEMORY, R_ErrorDescription(D3DERR_OUTOFVIDEOMEMORY));
}

// For Image_CreateCubeTexture_PC (Store 1401DB1E0).
extern "C" void Vk_Image_CreateCubeTexture_PC(GfxImage *image, unsigned short edgeLen, int mipmapCount, int format)
{
	image->width = edgeLen;
	image->height = edgeLen;
	image->depth = 1;
	image->mapType = 5;  // MAPTYPE_CUBE
	if (!data_14442F436)  // the device can't mipmap cubes
		mipmapCount = 1;
	VkTextureParms parms = {};
	parms.width = parms.height = edgeLen;
	parms.depth = 1;
	parms.levels = mipmapCount;
	parms.pool = 1;  // D3DPOOL_MANAGED
	parms.d3dFormat = format;
	parms.cube = true;
	if (!Image_CreateTexture(image, &parms))
		Com_Error(ERR_DROP, "CreateCubeTexture ( %s, %i, %i, %i ) failed: %08x = %s", image->name, image->width, mipmapCount,
			format, D3DERR_OUTOFVIDEOMEMORY, R_ErrorDescription(D3DERR_OUTOFVIDEOMEMORY));
}

// For Image_GetSurface (Store 1401DB2C0): a texture stands for its first level's surface, with a reference more.
extern "C" IDirect3DSurface9 *Vk_Image_GetSurface(const GfxImage *image)
{
	VkTexture_AddReference(VkTextureOf(image->texture));
	return (IDirect3DSurface9 *)image->texture;
}

static unsigned int R_AtLeast(unsigned int value, unsigned int least)
{
	return value > least ? value : least;
}

// For Load_Texture (Store 1401DB500), which makes a loaded image's texture: its own code, with the volume and the cube
// made by the functions the original has inlined.
extern "C" void Vk_Load_Texture(GfxImageLoadDef **loadDef, GfxImage *image)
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
		Image_Create3DTexture_PC(image, image->width, image->height, image->depth, load->levelCount, 0, format);
		break;
	default:
		Image_CreateCubeTexture_PC(image, image->width, load->levelCount, format);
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

// The bytes from one row of texels (of blocks for DXT) to the next in the game's data; 0 for a format whose texels
// Image_Upload2D_CopyDataBlock_PC, which the originals copy with, leaves out.
static unsigned int SourceRowBytes(int format, unsigned int width, unsigned int *rowsPerBlock)
{
	*rowsPerBlock = 1;
	switch (format)
	{
	case 0x15:  // D3DFMT_A8R8G8B8
	case 0x16:  // D3DFMT_X8R8G8B8
	case 0x72:  // D3DFMT_R32F
		return width * 4;
	case 0x1C:  // D3DFMT_A8
	case 0x32:  // D3DFMT_L8
		return width;
	case 0x33:  // D3DFMT_A8L8
		return width * 2;
	case 0x74:  // D3DFMT_A32B32G32R32F
		return width * 16;
	case 0x31545844:  // DXT1
		*rowsPerBlock = 4;
		return ((width + 3) >> 2) * 8;
	case 0x33545844:  // DXT3
	case 0x35545844:  // DXT5
		*rowsPerBlock = 4;
		return ((width + 3) >> 2) * 16;
	default:
		return 0;
	}
}

// For Image_Upload3D_CopyData_PC (Store 1401DC600): a volume's level, straight from the game's data. X8R8G8B8 slices are
// 3 bytes a pixel apart in it, as in the original (bugs.tsv B0037).
extern "C" void Vk_Image_Upload3D_CopyData_PC(const GfxImage *image, int format, unsigned int mipLevel,
	const unsigned char *src)
{
	unsigned int shift = mipLevel & 0x1F;
	unsigned int width = R_AtLeast(image->width >> shift, 1);
	unsigned int height = R_AtLeast(image->height >> shift, 1);
	unsigned int depth = R_AtLeast(image->depth >> shift, 1);
	unsigned int rowsPerBlock;
	unsigned int rowBytes = SourceRowBytes(format, width, &rowsPerBlock);
	if (!rowBytes)
		return;
	unsigned int sliceBytes = format == 0x16 ? height * width * 3 : (height + rowsPerBlock - 1) / rowsPerBlock * rowBytes;
	VkTexture_Write(VkTextureOf(image->texture), 0, mipLevel, 0, 0, 0, width, height, depth, src, rowBytes, sliceBytes);
}

// For Image_UploadData (Store 1401DC7F0).
extern "C" void Vk_Image_UploadData(const GfxImage *image, int format, int face, unsigned int mipLevel,
	const unsigned char *src)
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
	unsigned int rowsPerBlock;
	unsigned int rowBytes = SourceRowBytes(format, width, &rowsPerBlock);
	if (!rowBytes)
		return;
	VkTexture_Write(VkTextureOf(image->texture), image->mapType == 3 ? 0 : face, mipLevel, 0, 0, 0, width, height, 1, src,
		rowBytes, 0);
}

// For RB_PatchModelLighting (Store 1401E8E20). The original writes into the locked volume, and without
// r_altModelLightingUpdate has Direct3D copy all of it again; here the boxes written are all that is copied either way.
extern "C" __attribute__((target("avx2"))) void Vk_RB_PatchModelLighting(const GfxModelLightingPatch *patchList, unsigned int patchCount)
{
	if (!patchCount)
		return;
	bool altUpdate = Dvar_GetBool("r_altModelLightingUpdate");
	VkTexture *texture = VkTextureOf((altUpdate ? data_1444406A0 : data_144440698)->texture);
	u32 rowPitch, slicePitch;
	unsigned char *bits = VkTexture_Lock(texture, 0, 0, &rowPitch, &slicePitch);
	if (!bits)
		return;
	data_144440728.RowPitch = rowPitch;
	data_144440728.SlicePitch = slicePitch;
	data_144440728.pBits = bits;
	VkLightVolume::Offsets(data_144436490, rowPitch, slicePitch);
	VkLightVolume::Changed changed;
	sub_1401B54D0(data_144440728.RowPitch, data_144440728.SlicePitch);
	for (unsigned int i = 0; i < patchCount; ++i)
	{
		const GfxModelLightingPatch *patch = &patchList[i];
		unsigned int left = (patch->modelLightingIndex & 0x3F) * 4;
		unsigned int top = (patch->modelLightingIndex >> 6) * 4;
		changed.Mark(patch->modelLightingIndex);
		unsigned char *texels = bits + rowPitch * top + left * 4;
		if (patch->colorsCount)
			sub_1401B2930(patch, texels);
		else
			VkLightVolume::Fill(texels, rowPitch, slicePitch, patch->groundLighting);
	}
	// Keep all writes in patch order, including duplicates. Only the final
	// dirty notifications can be reordered while the shadow remains locked.
	changed.Runs([&](u32 x, u32 y, u32 width) {
		const VkTextureBox box = {0, 0, x, y, 0, width, 4, 4};
		VkTexture_AddDirtyBox(texture, &box);
	});
	VkTexture_Unlock(texture, 0, 0, false);
	data_144440728.pBits = nullptr;
	if (altUpdate)
		VkTexture_Update(texture, VkTextureOf(data_144440698->texture));
}

// The depth-stencil surface the post effect targets share: the scene's own without multisampling, otherwise one more
// made once.
static IDirect3DSurface9 *R_AssignSingleSampleDepthStencilSurface()
{
	IDirect3DSurface9 *surface = dx.singleSampleDepthStencilSurface;
	if (!surface && dx.multiSampleType == 0)
	{
		surface = gfxRenderTargets[1].depthStencil;
		dx.singleSampleDepthStencilSurface = surface;
	}
	if (surface)
	{
		VkTexture_AddReference(VkTextureOf(surface));
		return surface;
	}
	VkTextureParms parms = {};
	parms.width = data_144432668;
	parms.height = data_14443266C;
	parms.depth = parms.levels = 1;
	parms.usage = 2;  // D3DUSAGE_DEPTHSTENCIL
	parms.d3dFormat = dx.depthStencilFormat;
	if (VkTexture *texture = VkTexture_Create(&parms))
		dx.singleSampleDepthStencilSurface = (IDirect3DSurface9 *)texture;
	else
		Com_Error(ERR_FATAL, "Couldn't create a %i x %i depth-stencil surface: %s\n", data_144432668, data_14443266C,
			R_ErrorDescription(D3DERR_OUTOFVIDEOMEMORY));
	return dx.singleSampleDepthStencilSurface;
}

// For R_InitFullscreenRenderTargetImage (Store 1401F5C50).
extern "C" void Vk_R_InitFullscreenRenderTargetImage(int imageProgType, FullscreenType screenType, unsigned char picmip,
	int format, int usage, GfxRenderTarget *renderTarget)
{
	int width = (screenType == FULLSCREEN_DISPLAY ? data_144432668 : data_144432660) >> picmip;
	int height = (screenType == FULLSCREEN_SCENE ? data_144432664 : data_14443266C) >> picmip;
	R_InitRenderTargetImage(imageProgType, width > 1 ? width : 1, height > 1 ? height : 1, format, usage, renderTarget);
	if (usage == 1)
		renderTarget->depthStencil = R_AssignSingleSampleDepthStencilSurface();
}
