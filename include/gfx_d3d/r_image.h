// gfx_d3d/r_image.h: creating images' textures, as far as reconstructed.
#pragma once

#include "gfx_d3d/r_state.h"

extern bool data_14442F436;  // the device can mipmap cube textures (D3DPTEXTURECAPS_MIPCUBEMAP)

void Image_Create1DTexture_PC(GfxImage *image, unsigned short width, int mipmapCount, unsigned int imageFlags,
	int format);
void Image_Create2DTexture_PC(GfxImage *image, unsigned short width, unsigned short height, int mipmapCount,
	unsigned int imageFlags, int format);
void Image_CreateCubeTexture_PC(GfxImage *image, unsigned short edgeLen, int mipmapCount, int format);
