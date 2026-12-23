// gfx_d3d/r_image.h: creating images' textures, as far as reconstructed.
#pragma once

#include "gfx_d3d/r_state.h"

// An image's texture as a zone stores it (GfxTextureLoad); the pixels follow for images that aren't streamed.
struct GfxImageLoadDef
{
	unsigned char levelCount;
	char unknown1[3];
	int flags;
	int format;
	int resourceSize;
	unsigned char data[1];
};
static_assert(__builtin_offsetof(GfxImageLoadDef, data) == 0x10, "GfxImageLoadDef::data (Store)");

extern const dvar_t *r_picmip_water;
extern bool data_14442F436;  // the device can mipmap cube textures (D3DPTEXTURECAPS_MIPCUBEMAP)

void Image_Create1DTexture_PC(GfxImage *image, unsigned short width, int mipmapCount, unsigned int imageFlags,
	int format);
void Image_Create2DTexture_PC(GfxImage *image, unsigned short width, unsigned short height, int mipmapCount,
	unsigned int imageFlags, int format);
void Image_CreateCubeTexture_PC(GfxImage *image, unsigned short edgeLen, int mipmapCount, int format);

int Image_CountMipmaps(unsigned int imageFlags, unsigned int width, unsigned int height, unsigned int depth);
unsigned int Image_SourceBytesPerSlice(int format, unsigned int width, unsigned int height, unsigned int depth);
int Image_CubemapFace(unsigned int faceIndex);
void Image_UploadData(const GfxImage *image, int format, int face, unsigned int mipLevel, const unsigned char *src);
bool Image_LoadFromFile(GfxImage *image);
bool sub_1401DD370(GfxImage *image);  // Image_LoadFromFile with another reader's callback
void Image_GetPicmip(const GfxImage *image, unsigned char *picmip);
void Image_Release(GfxImage *image);
bool Image_AssignDefaultTexture(GfxImage *image);
void Image_UpdatePicmip(GfxImage *image);
void R_DelayLoadImage(GfxImage *image);
void R_ReleaseLostImage(GfxImage *image);

// Every image there is, as DB_EnumXAssets_FastFile's callback collects them (ImageList).
struct ImageList
{
	unsigned int count;
	GfxImage *image[0x2000];
};
void R_GetImageList(void *header, void *imageList);
bool imagecompare(const GfxImage *image1, const GfxImage *image2);
void sub_1401DAA50(GfxImage **first, GfxImage **last, long long ideal,
	bool (*less)(const GfxImage *, const GfxImage *));
void DB_EnumXAssets_FastFile(int type, void (*func)(void *, void *), void *data, bool includeOverride);
void R_ImageList_f();
void DB_LoadedExternalData(int size);
void Load_Texture(GfxImageLoadDef **loadDef, GfxImage *image);
void Image_Create3DTexture_PC(GfxImage *image, unsigned short width, unsigned short height, unsigned short depth,
	int mipmapCount, unsigned int imageFlags, int format);
void Image_Upload2D_CopyDataBlock_PC(int width, int height, const unsigned char *src, int format, int dstPitch,
	unsigned char *dst);
void Image_Upload3D_CopyData_PC(const GfxImage *image, int format, unsigned int mipLevel, const unsigned char *src);
void Image_TrackTexture(GfxImage *image, unsigned int imageFlags, int format, int width, int height, int depth);
void Image_Setup(GfxImage *image, int width, int height, int depth, unsigned int imageFlags, int format,
	const char *name);
void Image_SetupRenderTarget(GfxImage *image, unsigned short width, unsigned short height, int format,
	const char *name);
extern GfxImage g_imageProgs[16];  // the images the renderer makes itself, by ImageProgType
extern const char *const g_imageProgNames[16];  // "$shadowmap_large" ...
GfxImage *Image_AllocProg(int imageProgType, unsigned char category, unsigned char semantic);
