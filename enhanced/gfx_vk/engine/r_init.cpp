// Vulkan's versions of gfx_d3d/r_init.cpp's functions (engine.h).

#include "engine.h"
#include "gfx_d3d/r_buffers.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_model_lighting.h"

void R_CreateDynamicBuffers();
void R_CreateParticleCloudBuffer();
void sub_140202C50();

// For R_CreateForInitOrReset (Store 1401DE770).
extern "C" bool Vk_R_CreateForInitOrReset()
{
	R_InitRenderTargets();
	RB_InitOcclusionQueries();
	if (!g_allocateMinimalResources)
	{
		R_InitRenderBuffers();
		R_InitModelLightingImage();
		sub_140202C50();
	}
	R_CreateDynamicBuffers();
	sub_1401B9600();
	if (!g_allocateMinimalResources)
		R_CreateParticleCloudBuffer();
	data_144435BF8 = 0;
	data_144435C50 = false;
	VkQuery *event = VkQuery_Create(8);  // D3DQUERYTYPE_EVENT
	if (!event)
		return false;
	data_144435C48 = (IDirect3DQuery9 *)event;
	for (IDirect3DQuery9 *&query : data_144435AF8)
	{
		event = VkQuery_Create(8);
		if (!event)
			return false;
		query = (IDirect3DQuery9 *)event;
	}
	if (!g_allocateMinimalResources)
	{
		sub_1401B7110();
		RB_AllocSunSpriteQueries();
		data_14442F440 = (IDirect3DQuery9 *)VkQuery_Create(9);  // D3DQUERYTYPE_OCCLUSION
	}
	return true;
}
