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

void Load_VertexBuffer(IDirect3DVertexBuffer9 **vb, const void *data, int sizeInBytes);
void R_FreeStaticVertexBuffer(IDirect3DVertexBuffer9 *vb);
void sub_1401E8DE0();           // ends the frame's use of the pre-tessellated index buffer
void R_ShutdownTempSkinBuf();
void R_DestroyDynamicBuffers();
void R_DestroyParticleCloudBuffer();
extern unsigned int data_1448614A0[];  // the static model cache's lists (s_cache); the first word is set once it is made
void sub_140202C80(int arg);

struct GfxDynamicBuffer;
void R_InitDynamicVertexBufferState(GfxDynamicBuffer *vb, int bytes);
void R_InitTempSkinBuf();
void R_CreateDynamicBuffers();

// The particle clouds' geometry (g_drawConsts in the reference).
extern IDirect3DVertexBuffer9 *particleCloudVertexBuffer;
extern IDirect3DIndexBuffer9 *particleCloudIndexBuffer;
extern IDirect3DVertexBuffer9 *particleCloudSparkVertexBuffer;
extern IDirect3DIndexBuffer9 *particleCloudSparkIndexBuffer;
int sub_1401C2BA0(const void *a, const void *b);
void R_CreateParticleCloudBuffer();
void sub_140203630(int arg);
void sub_140202C50();
extern IDirect3DVertexBuffer9 *data_14419D0F0;  // the static model cache's vertices
