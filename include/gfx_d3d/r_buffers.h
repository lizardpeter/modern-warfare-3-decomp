// gfx_d3d/r_buffers.h: allocating vertex and index buffers, as far as reconstructed.
#pragma once

#include "gfx_d3d/d3d9_device.h"

struct dvar_t;
extern const dvar_t *r_loadForRenderer;

const char *R_ErrorDescription(long hr);
char *va(const char *format, ...);

void *R_AllocDynamicVertexBuffer(IDirect3DVertexBuffer9 **vb, int sizeInBytes);
void *sub_1401C1FE0(IDirect3DIndexBuffer9 **ib, int sizeInBytes);
void *R_AllocStaticVertexBuffer(IDirect3DVertexBuffer9 **vb, int sizeInBytes);

struct GfxDynamicBuffer;
void R_InitDynamicVertexBufferState(GfxDynamicBuffer *vb, int bytes);
void R_InitTempSkinBuf();
void R_CreateDynamicBuffers();
