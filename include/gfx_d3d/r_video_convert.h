// gfx_d3d/r_video_convert.h: converting the frame to planar YUV on the GPU for video capture (PC only; the original
// file's name isn't known).
#pragma once

#include "gfx_d3d/r_state.h"

struct GfxVideoConvert
{
	bool inited;
	int width;
	int height;
	unsigned char *planeY;  // width x height
	unsigned char *planeU;  // a quarter of that
	unsigned char *planeV;
	IDirect3DBaseTexture9 *target;    // the converted frame: Y in red, a quarter of U in green and of V in blue
	IDirect3DBaseTexture9 *source;    // the frame, scaled to the video's size
	IDirect3DBaseTexture9 *readback;  // system memory
	IDirect3DPixelShader9 *pixelShader;
	IDirect3DVertexShader9 *vertexShader;
	IDirect3DVertexBuffer9 *vertexBuffer;
	IDirect3DVertexDeclaration9 *vertexDecl;
};
static_assert(__builtin_offsetof(GfxVideoConvert, planeY) == 0x10, "GfxVideoConvert::planeY (Store)");
static_assert(__builtin_offsetof(GfxVideoConvert, target) == 0x28, "GfxVideoConvert::target (Store)");
static_assert(__builtin_offsetof(GfxVideoConvert, vertexDecl) == 0x58, "GfxVideoConvert::vertexDecl (Store)");

extern GfxVideoConvert data_1448D0E40;
extern const unsigned int data_14049DE30[];  // the vertex shader (vs_3_0): position and texture coordinates as they are
extern const unsigned int data_14049DEE0[];  // the pixel shader (ps_3_0): BT.601 studio-range YUV, U and V divided by 4

void sub_14021C3D0();
void sub_14021BF30();
void sub_14043AD38(void *memory);  // operator delete
void sub_14021C6D0();
