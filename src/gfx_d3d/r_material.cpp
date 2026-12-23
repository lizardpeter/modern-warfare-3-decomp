// gfx_d3d/r_material.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_material.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_buffers.h"
#include "qcommon/dvar.h"

#include <string.h>
#include <windows.h>

static inline bool R_ShaderIsForRenderer(const GfxShaderLoadDef *loadDef)
{
	return loadDef->program && r_loadForRenderer->current.enabled
		&& loadDef->loadForRenderer == r_rendererInUse->current.integer;
}

// The time spent creating shaders: past 10 ms, the loading thread gives the others a moment.
static inline void R_AddShaderTime(unsigned long long ticks)
{
	data_1444361B0 += ticks;
	if ((double)data_1444361B0 * msecPerRawTimerTick > 10.0)
	{
		Sleep(1);
		data_1444361B0 = 0;
	}
}

static inline void R_CreatePixelShader(const GfxShaderLoadDef *loadDef, MaterialPixelShader *pixelShader)
{
	if (!R_ShaderIsForRenderer(loadDef))
	{
		pixelShader->ps = nullptr;
		return;
	}
	unsigned long long start = __builtin_ia32_rdtsc();
	Sys_TempPriority priority;
	Sys_TempPriorityAtLeastNormalBegin(&priority);
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->CreatePixelShader(device, loadDef->program, &pixelShader->ps);
	Sys_TempPriorityAtLeastNormalEnd(&priority);
	R_AddShaderTime(__builtin_ia32_rdtsc() - start);
}

// A displacement shader reads float textures in the vertex shader: without them it isn't created.
static inline void R_CreateVertexShader(const GfxShaderLoadDef *loadDef, MaterialVertexShader *vertexShader)
{
	if (!R_ShaderIsForRenderer(loadDef) || (!data_14442F438 && strstr(vertexShader->name, "_displace")))
	{
		vertexShader->vs = nullptr;
		return;
	}
	unsigned long long start = __builtin_ia32_rdtsc();
	Sys_TempPriority priority;
	Sys_TempPriorityAtLeastNormalBegin(&priority);
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->CreateVertexShader(device, loadDef->program, &vertexShader->vs);
	Sys_TempPriorityAtLeastNormalEnd(&priority);
	R_AddShaderTime(__builtin_ia32_rdtsc() - start);
}

// Store 1401E6210  gfx_d3d/r_material.cpp:348 (the PC version)
void Load_CreateMaterialPixelShader(const GfxShaderLoadDef *loadDef, MaterialPixelShader *pixelShader)
{
	R_CreatePixelShader(loadDef, pixelShader);
}

// Store 1401E6320  gfx_d3d/r_material.cpp:335 (the PC version)
void Load_CreateMaterialVertexShader(const GfxShaderLoadDef *loadDef, MaterialVertexShader *vertexShader)
{
	R_CreateVertexShader(loadDef, vertexShader);
}

// Store 1401E6AC0  gfx_d3d/r_material.cpp (PC only: 1401E6A60's callback for every pixel shader)
void sub_1401E6AC0(MaterialPixelShader *pixelShader)
{
	R_CreatePixelShader(&pixelShader->loadDef, pixelShader);
}

// Store 1401E6BE0  gfx_d3d/r_material.cpp (PC only: 1401E6A60's callback for every vertex shader)
void sub_1401E6BE0(MaterialVertexShader *vertexShader)
{
	R_CreateVertexShader(&vertexShader->loadDef, vertexShader);
}

// Store 1401E6910  gfx_d3d (PC)
void sub_1401E6910(MaterialVertexShader *vertexShader)
{
	if (vertexShader->vs)
		R_ReleaseAndClear(vertexShader->vs);
}

// Store 1401E6960  gfx_d3d (PC)
void sub_1401E6960(MaterialPixelShader *pixelShader)
{
	if (pixelShader->ps)
		R_ReleaseAndClear(pixelShader->ps);
}

static inline void R_ReleaseVertexDecls(MaterialVertexDeclaration *vertexDecl)
{
	for (int i = 0; i < 16; ++i)
	{
		if (vertexDecl->routing.decl[i])
			R_ReleaseAndClear(vertexDecl->routing.decl[i]);
	}
}

// Store 1401E69B0  gfx_d3d (PC)
void sub_1401E69B0(MaterialVertexDeclaration *vertexDecl)
{
	R_ReleaseVertexDecls(vertexDecl);
}

// Store 1401E6A10  gfx_d3d (PC)
void sub_1401E6A10(MaterialVertexDeclaration *vertexDecl)
{
	R_ReleaseVertexDecls(vertexDecl);
}
