// Vulkan's versions of gfx_d3d/r_init.cpp's and r_rendertarget.cpp's functions (engine.h).

#include "engine.h"
#include "gfx_d3d/r_buffers.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_model_lighting.h"
#include "gfx_d3d/r_rendertarget.h"
#include "universal/q_shared.h"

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

// The depth-stencil surface the post effect targets share: the scene's own without multisampling, otherwise one more made
// once, at the display's size.
static IDirect3DSurface9 *SingleSampleDepthStencil()
{
	if (!dx.singleSampleDepthStencilSurface && dx.multiSampleType == 0)
		dx.singleSampleDepthStencilSurface = gfxRenderTargets[1].depthStencil;
	if (dx.singleSampleDepthStencilSurface)
	{
		VkTexture_AddReference(VkTextureOf(dx.singleSampleDepthStencilSurface));
		return dx.singleSampleDepthStencilSurface;
	}
	const int width = data_144432668, height = data_14443266C;
	VkTextureParms parms = {};
	parms.width = width;
	parms.height = height;
	parms.depth = parms.levels = 1;
	parms.usage = 2;  // D3DUSAGE_DEPTHSTENCIL
	parms.d3dFormat = dx.depthStencilFormat;
	dx.singleSampleDepthStencilSurface = (IDirect3DSurface9 *)VkTexture_Create(&parms);
	if (!dx.singleSampleDepthStencilSurface)
		Com_Error(ERR_FATAL, "Couldn't create a %i x %i depth-stencil surface: %s\n", width, height, gfxVk.error);
	return dx.singleSampleDepthStencilSurface;
}

// For R_InitFullscreenRenderTargetImage (Store 1401F5C50).
extern "C" void Vk_R_InitFullscreenRenderTargetImage(int imageProgType, FullscreenType screenType, unsigned char picmip,
	int format, int usage, GfxRenderTarget *renderTarget)
{
	const int width = (screenType == FULLSCREEN_DISPLAY ? data_144432668 : data_144432660) >> picmip;
	const int height = (screenType == FULLSCREEN_SCENE ? data_144432664 : data_14443266C) >> picmip;
	R_InitRenderTargetImage(imageProgType, width > 1 ? width : 1, height > 1 ? height : 1, format, usage, renderTarget);
	if (usage == 1)
		renderTarget->depthStencil = SingleSampleDepthStencil();
}
