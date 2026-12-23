// Vulkan's versions of gfx_d3d/r_material.cpp's and r_state_vertex.cpp's functions (engine.h): shaders and vertex
// declarations made as their zone loads, on the loading thread.

#include <string.h>
#include <windows.h>

#include "engine.h"
#include "gfx_d3d/r_buffers.h"
#include "gfx_d3d/r_material.h"
#include "gfx_d3d/r_state_vertex.h"
#include "gfx_d3d/r_init.h"
#include "qcommon/dvar.h"

static bool IsForRenderer(const GfxShaderLoadDef *loadDef)
{
	return loadDef->program && r_loadForRenderer->current.enabled && loadDef->loadForRenderer == r_rendererInUse->current.integer;
}

// The original's way of making one: at normal priority at least, and past 10 ms of it the other threads get a moment.
static VkEngineShader *CreateShader(GfxVkStage stage, const GfxShaderLoadDef *loadDef, const char *name)
{
	const unsigned long long start = __builtin_ia32_rdtsc();
	Sys_TempPriority priority;
	Sys_TempPriorityAtLeastNormalBegin(&priority);
	VkEngineShader *shader = VkShader_Create(stage, loadDef->program, loadDef->programSize, name);
	Sys_TempPriorityAtLeastNormalEnd(&priority);
	data_1444361B0 += __builtin_ia32_rdtsc() - start;
	if ((double)data_1444361B0 * msecPerRawTimerTick > 10.0)
	{
		Sleep(1);
		data_1444361B0 = 0;
	}
	return shader;
}

static void CreatePixelShader(const GfxShaderLoadDef *loadDef, MaterialPixelShader *pixelShader)
{
	pixelShader->ps = !IsForRenderer(loadDef) ? nullptr
		: (IDirect3DPixelShader9 *)CreateShader(GFXVK_PS, loadDef, pixelShader->name);
}

static void CreateVertexShader(const GfxShaderLoadDef *loadDef, MaterialVertexShader *vertexShader)
{
	// a displacement shader reads float textures: not made where the vertex shader can't
	const bool made = IsForRenderer(loadDef) && (data_14442F438 || !strstr(vertexShader->name, "_displace"));
	vertexShader->vs = !made ? nullptr : (IDirect3DVertexShader9 *)CreateShader(GFXVK_VS, loadDef, vertexShader->name);
}

// For Load_CreateMaterialPixelShader (Store 1401E6210). `loadDef` may lie in the shader itself.
extern "C" void Vk_Load_CreateMaterialPixelShader(const GfxShaderLoadDef *loadDef, MaterialPixelShader *pixelShader)
{
	CreatePixelShader(loadDef, pixelShader);
}

// For Load_CreateMaterialVertexShader (Store 1401E6320).
extern "C" void Vk_Load_CreateMaterialVertexShader(const GfxShaderLoadDef *loadDef, MaterialVertexShader *vertexShader)
{
	CreateVertexShader(loadDef, vertexShader);
}

// For sub_1401E6AC0 and sub_1401E6BE0: every loaded shader again.
extern "C" void Vk_sub_1401E6AC0(MaterialPixelShader *pixelShader)
{
	CreatePixelShader(&pixelShader->loadDef, pixelShader);
}

extern "C" void Vk_sub_1401E6BE0(MaterialVertexShader *vertexShader)
{
	CreateVertexShader(&vertexShader->loadDef, vertexShader);
}

// Material_BuildVertexDecl: a shader's inputs taken from one vertex type, or null when the type lacks one of them.
static const GfxVkVertexLayout *BuildVertexDecl(const MaterialStreamRouting *routing, int streamCount,
	const stream_source_info_t *sourceTable)
{
	D3DVERTEXELEMENT9 elements[256];
	int count = 0;
	for (; count < streamCount; count++)
	{
		const stream_source_info_t *source = &sourceTable[routing[count].source];
		if (source->Stream == 0xFF)
			return nullptr;
		// ordered by stream, as Direct3D wanted them
		int at = count;
		for (; at > 0 && elements[at - 1].Stream > source->Stream; at--)
			elements[at] = elements[at - 1];
		const stream_dest_info_t *dest = &s_streamDestInfo[routing[count].dest];
		elements[at] = {source->Stream, source->Offset, source->Type, 0, dest->Usage, dest->UsageIndex};
	}
	elements[count] = {0xFF, 0, 17, 0, 0, 0};  // D3DDECL_END
	return VkLayout_Create(elements);
}

static void BuildVertexDecls(MaterialVertexStreamRouting *routing, int streamCount)
{
	const bool made = r_loadForRenderer->current.enabled && streamCount;
	for (int type = 0; type < 16; ++type)
		routing->decl[type] = !made ? nullptr
			: (IDirect3DVertexDeclaration9 *)BuildVertexDecl(routing->data, streamCount, s_streamSourceInfo[type]);
}

// For Load_BuildVertexDecl (Store 1402023E0).
extern "C" void Vk_Load_BuildVertexDecl(MaterialVertexDeclaration **mtlVertDecl)
{
	BuildVertexDecls(&(*mtlVertDecl)->routing, (*mtlVertDecl)->streamCount);
}

// For sub_140202610, the zone loader's form of it.
extern "C" void Vk_sub_140202610(MaterialVertexStreamRouting *routing, int streamCount)
{
	BuildVertexDecls(routing, streamCount);
}
