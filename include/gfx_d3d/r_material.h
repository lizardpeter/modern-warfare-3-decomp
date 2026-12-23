// gfx_d3d/r_material.h: creating the materials' device objects, as far as reconstructed.
#pragma once

#include "gfx_d3d/r_state.h"

struct Sys_TempPriority
{
	void *threadHandle;
	int oldPriority;
};

extern const dvar_t *r_rendererInUse;
extern bool data_14442F438;                // gfxMetrics.canSampleVertexFloat: A32B32G32R32F vertex textures work
extern unsigned long long data_1444361B0;  // time stamp ticks spent creating shaders since the last yield

void Sys_TempPriorityAtLeastNormalBegin(Sys_TempPriority *state);
void Sys_TempPriorityAtLeastNormalEnd(Sys_TempPriority *state);
void Load_CreateMaterialPixelShader(const GfxShaderLoadDef *loadDef, MaterialPixelShader *pixelShader);
void Load_CreateMaterialVertexShader(const GfxShaderLoadDef *loadDef, MaterialVertexShader *vertexShader);
void sub_1401E6AC0(MaterialPixelShader *pixelShader);
void sub_1401E6BE0(MaterialVertexShader *vertexShader);
// The callbacks that release every shader and vertex declaration before a device reset. The Store build has each twice:
// 1401E68C0 enumerates with the first copy (the vertex and pixel shaders share it), nothing calls the second.
void sub_1401E6910(MaterialVertexShader *vertexShader);
void sub_1401E6960(MaterialPixelShader *pixelShader);
void sub_1401E69B0(MaterialVertexDeclaration *vertexDecl);
void sub_1401E6A10(MaterialVertexDeclaration *vertexDecl);
