// Vulkan's versions of the functions that let go of Direct3D objects, or ask one of them something (engine.h). A texture or
// buffer released is freed when the GPU is done with it. Shaders and vertex layouts are kept for the next map (vk_draw.cpp):
// letting go of one only forgets it.

#include <windows.h>

#include <math.h>
#include <string.h>

#include "engine.h"
#include "gfx_d3d/r_buffers.h"
#include "gfx_d3d/r_draw_staticmodel.h"
#include "gfx_d3d/r_image.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_material.h"
#include "gfx_d3d/r_rendertarget.h"
#include "gfx_d3d/r_video_convert.h"
#include "gfx_d3d/r_workercmds.h"
#include "gfx_d3d/rb_backend.h"
#include "qcommon/dvar.h"
#include "universal/q_shared.h"

template <class T> static void ReleaseBuffer(T *&buffer)
{
	VkGeometryBuffer_Release((VkGeometryBuffer *)buffer);
	buffer = nullptr;
}

template <class T> static void ReleaseTexture(T *&texture)
{
	VkTexture_Release((VkTexture *)texture);
	texture = nullptr;
}

// ---- vertex and index buffers -------------------------------------------------------------------------------
// For R_FreeStaticVertexBuffer (Store 1401C2A50).
extern "C" void Vk_R_FreeStaticVertexBuffer(IDirect3DVertexBuffer9 *vb)
{
	ReleaseBuffer(vb);
}

// For R_DestroyDynamicBuffers (Store 1401C2890).
extern "C" void Vk_R_DestroyDynamicBuffers()
{
	sub_1401E8DE0();
	for (int i = 0; i < 2; ++i)
		ReleaseBuffer(data_14419D0F8[i].buffer);
	ReleaseBuffer(data_14419D138.buffer);
	for (int i = 0; i < 2; ++i)
		ReleaseBuffer(data_14419D158[i].buffer);
	ReleaseBuffer(data_14419D190.buffer);
	R_ShutdownTempSkinBuf();
}

// For R_DestroyParticleCloudBuffer (Store 1401C2990).
extern "C" void Vk_R_DestroyParticleCloudBuffer()
{
	ReleaseBuffer(particleCloudVertexBuffer);
	ReleaseBuffer(particleCloudIndexBuffer);
	ReleaseBuffer(particleCloudSparkVertexBuffer);
	ReleaseBuffer(particleCloudSparkIndexBuffer);
}

// For sub_140202C80: the static model cache.
extern "C" void Vk_sub_140202C80(int arg)
{
	if (*(void **)data_1448614A0)
	{
		if (data_144431BB0)
		{
			for (unsigned int i = 0; i < data_144431BB0->smodelCount; ++i)
				memset((void *)data_144431BB0->smodelDrawInsts[i].cacheId, 0, sizeof(data_144431BB0->smodelDrawInsts[i].cacheId));
		}
		sub_140203630(arg);
	}
	ReleaseBuffer(data_14419D0F0);
}

static void ShutdownMesh(GfxMeshData *mesh)
{
	sub_14030D600(mesh->indices);
	ReleaseBuffer(mesh->vbBuffer);
}

// For R_ShutdownRenderBuffers (Store 1401F52B0).
extern "C" void Vk_R_ShutdownRenderBuffers()
{
	for (int i = 0; i < 2; ++i)
	{
		GfxBackEndData *data = &data_144440C00[i];
		data->endFence = nullptr;
		data->preTessIb = nullptr;
		static const int order[5] = {1, 0, 2, 3, 4};
		for (int mesh : order)
			ShutdownMesh(&data->mesh[mesh]);
	}
	dx.swapFence = nullptr;
	for (int i = 0; i < 4; ++i)
		ShutdownMesh(&data_1444361E0[i].mesh);
	for (int i = 0; i < 4; ++i)
		ShutdownMesh(&data_1444362E0[i]);
	for (int i = 0; i < 2; ++i)
		ShutdownMesh(&data_1444363A0[i]);
	sub_1401C2B80(data_14419D0E0);
}

// ---- shaders and vertex declarations --------------------------------------------------------------------------
extern "C" void Vk_sub_1401E6910(MaterialVertexShader *vertexShader)
{
	vertexShader->vs = nullptr;
}

extern "C" void Vk_sub_1401E6960(MaterialPixelShader *pixelShader)
{
	pixelShader->ps = nullptr;
}

static void ForgetLayouts(MaterialVertexDeclaration *vertexDecl)
{
	for (int i = 0; i < 16; ++i)
		vertexDecl->routing.decl[i] = nullptr;
}

extern "C" void Vk_sub_1401E69B0(MaterialVertexDeclaration *vertexDecl)
{
	ForgetLayouts(vertexDecl);
}

extern "C" void Vk_sub_1401E6A10(MaterialVertexDeclaration *vertexDecl)
{
	ForgetLayouts(vertexDecl);
}

// ---- images ------------------------------------------------------------------------------------------------
// For Image_Release (Store 1401DB3A0).
extern "C" void Vk_Image_Release(GfxImage *image)
{
	ReleaseTexture(image->texture);
	image->cardMemory = 0;
	image->cardMemory2 = 0;
}

// For Image_AssignDefaultTexture (Store 1401DADC0).
extern "C" bool Vk_Image_AssignDefaultTexture(GfxImage *image)
{
	if (image->mapType != 3)  // MAPTYPE_2D
		return false;
	const GfxImage *source;
	if (image->semantic == 5)  // TS_NORMAL_MAP
		source = data_144431AB0;
	else if (image->semantic == 8)  // TS_SPECULAR_MAP
		source = data_144431A90;
	else
		source = data_144431A88;
	if (!source || !source->texture)
		return false;
	image->texture = source->texture;
	VkTexture_AddReference(VkTextureOf(image->texture));
	return true;
}

// For Image_UpdatePicmip (Store 1401DB440).
extern "C" void Vk_Image_UpdatePicmip(GfxImage *image)
{
	if (image->category != 3 || (image->flags & 2))  // IMG_CATEGORY_LOAD_FROM_FILE; noPicmip
		return;
	unsigned char picmip[2];
	Image_GetPicmip(image, picmip);
	if (image->picmip[0] == picmip[0])
		return;
	Image_Release(image);
	if (!sub_1401DD370(image) && !Image_AssignDefaultTexture(image))
		Com_Error(ERR_FATAL, "failed to load image '%s'", image->name);
}

// For R_DelayLoadImage (Store 1401DB890).
extern "C" void Vk_R_DelayLoadImage(GfxImage *image)
{
	int externalDataSize = image->cardMemory;
	image->cardMemory = 0;
	image->cardMemory2 = 0;
	if (r_loadForRenderer->current.enabled)
	{
		if (!Image_LoadFromFile(image))
			Image_AssignDefaultTexture(image);
		if (!image->texture)
			Com_Error(ERR_DROP, "Couldn't load image '%s'\n", image->name);
	}
	DB_LoadedExternalData(externalDataSize);
}

// For R_ReleaseLostImage (Store 1401DB920).
extern "C" void Vk_R_ReleaseLostImage(GfxImage *image)
{
	if (image->category >= 5)  // IMG_CATEGORY_WATER, IMG_CATEGORY_RENDERTARGET
		Image_Release(image);
}

// For R_ImageList_f (Store 1401DB950): the original lists the images, asks each for its size and prints nothing.
extern "C" void Vk_R_ImageList_f()
{
}

// For sub_1401B9370: the ambient occlusion's random rotations. The texture's own row length is used, where the original takes
// 16 bytes for it (bugs.tsv B0038).
extern "C" void Vk_sub_1401B9370(GfxImage *image)
{
	static const unsigned char texels[16] = {5, 7, 13, 9, 15, 0, 3, 2, 11, 1, 12, 14, 4, 8, 6, 10};
	u32 rowPitch, slicePitch;
	u8 *pixels = VkTexture_Lock(VkTextureOf(image->texture), 0, 0, &rowPitch, &slicePitch);
	if (!pixels)
		return;
	for (int i = 0; i < 16; ++i)
	{
		float angle = (float)i * 3.1415927f * 0.0625f;
		unsigned short *pixel = (unsigned short *)(pixels + texels[i] / 4 * rowPitch) + 2 * (texels[i] % 4);
		pixel[0] = sub_1401B8DB0(sinf(angle));
		pixel[1] = sub_1401B8DB0(cosf(angle));
	}
	VkTexture_Unlock(VkTextureOf(image->texture), 0, 0, true);
}

// ---- render targets ------------------------------------------------------------------------------------------
// For R_GetDepthStencilFormat (Store 1401F5BC0): D24S8, which holds every depth the game's vertex shaders make as finely as
// the float format the original prefers does near the far plane, where it matters.
extern "C" unsigned int Vk_R_GetDepthStencilFormat(unsigned int renderTargetFormat)
{
	(void)renderTargetFormat;
	return 0x4B;
}

static void ShareRenderTarget(int from, int to)
{
	gfxRenderTargets[to] = gfxRenderTargets[from];
	if (gfxRenderTargets[to].color)
		VkTexture_AddReference(VkTextureOf(gfxRenderTargets[to].color));
	if (gfxRenderTargets[to].depthStencil)
		VkTexture_AddReference(VkTextureOf(gfxRenderTargets[to].depthStencil));
}

// For R_InitShadowmapRenderTarget (Store 1401F6250). The shadow map is a depth texture (Vk_R_StoreDirect3DCaps); in place of
// the colour surface nobody reads, a texture without an image: it only tells the two shadow targets apart.
extern "C" void Vk_R_InitShadowmapRenderTarget(int imageProgType, unsigned short tileRes, unsigned short tileCount,
	GfxRenderTarget *renderTarget)
{
	unsigned short width = tileRes;
	unsigned short height = tileRes * tileCount;
	R_InitRenderTargetImage(imageProgType, width, height, data_14442F428, 0, renderTarget);
	VkTexture *none = VkTexture_CreateNone(width, height);
	if (!none)
		Com_Error(ERR_FATAL, "Couldn't create a %i x %i render target surface: %s\n", width, height, gfxVk.error);
	renderTarget->color = (IDirect3DSurface9 *)none;
}

// For R_InitRenderTargets (Store 1401F5E40), which says what each is for.
extern "C" void Vk_R_InitRenderTargets()
{
	GfxRenderTarget *frameBuffer = &gfxRenderTargets[1];
	frameBuffer->width = data_144432668;
	frameBuffer->height = data_14443266C;
	frameBuffer->image = nullptr;
	dx.windows[0].swapChain = nullptr;
	frameBuffer->color = (IDirect3DSurface9 *)VkRenderer_BackBuffer();
	frameBuffer->depthStencil = nullptr;
	if (!g_allocateMinimalResources)
	{
		VkTextureParms parms = {};
		parms.width = data_144432668;
		parms.height = data_14443266C;
		parms.depth = parms.levels = 1;
		parms.usage = 2;  // D3DUSAGE_DEPTHSTENCIL
		parms.d3dFormat = dx.depthStencilFormat;
		parms.samples = dx.multiSampleType;
		VkTexture *depth = VkTexture_Create(&parms);
		if (!depth)
			Com_Error(ERR_FATAL, "Couldn't create a %i x %i depth-stencil surface: %s\n", data_144432668, data_14443266C,
				gfxVk.error);
		frameBuffer->depthStencil = (IDirect3DSurface9 *)depth;
	}
	ShareRenderTarget(1, 2);
	if (g_allocateMinimalResources)
		return;

	const unsigned int format = VkTextureOf(frameBuffer->color)->d3dFormat;
	R_InitFullscreenRenderTargetImage(7, FULLSCREEN_SCENE, 0, format, 1, &gfxRenderTargets[4]);
	if (r_floatz->current.enabled)
		R_InitFullscreenRenderTargetImage(2, FULLSCREEN_SCENE, 0, 0x72, 1, &gfxRenderTargets[5]);  // D3DFMT_R32F
	ShareRenderTarget(4, 3);
	R_InitRenderTargetImage(8, data_144432668 > 1 ? data_144432668 : 1, data_14443266C > 1 ? data_14443266C : 1, format, 2,
		&gfxRenderTargets[0]);
	R_InitShadowmapRenderTarget(0, data_144432672, 2, &gfxRenderTargets[10]);
	R_InitShadowmapRenderTarget(1, data_144432670, 4, &gfxRenderTargets[11]);
	if (r_ssao->current.integer)
	{
		R_InitFullscreenRenderTargetImage(13, FULLSCREEN_SCENE, 1, format, 1, &gfxRenderTargets[12]);
		R_InitFullscreenRenderTargetImage(14, FULLSCREEN_SCENE, 1, format, 1, &gfxRenderTargets[13]);
		R_InitFullscreenRenderTargetImage(15, FULLSCREEN_SCENE, 1, 0x72, 1, &gfxRenderTargets[14]);
	}
	R_InitFullscreenRenderTargetImage(3, FULLSCREEN_SCENE, 0, format, 1, &gfxRenderTargets[8]);
	R_InitFullscreenRenderTargetImage(4, FULLSCREEN_SCENE, 0, format, 1, &gfxRenderTargets[9]);
	R_InitFullscreenRenderTargetImage(5, FULLSCREEN_SCENE, 0, format, 1, &gfxRenderTargets[6]);
	R_InitFullscreenRenderTargetImage(6, FULLSCREEN_SCENE, 0, format, 1, &gfxRenderTargets[7]);
}

// For R_ShutdownRenderTargets (Store 1401F6360).
extern "C" void Vk_R_ShutdownRenderTargets()
{
	for (int i = 0; i < 15; ++i)
	{
		GfxRenderTarget *renderTarget = &gfxRenderTargets[i];
		ReleaseTexture(renderTarget->color);
		ReleaseTexture(renderTarget->depthStencil);
		if (renderTarget->image)
			Image_Release((GfxImage *)renderTarget->image);
	}
	memset(gfxRenderTargets, 0, 15 * sizeof(GfxRenderTarget));
	dx.singleSampleDepthStencilSurface = nullptr;
}

// ---- the render workers' fence -------------------------------------------------------------------------------
static int EndFencePending()
{
	IDirect3DQuery9 *fence = data_144440B80->endFence;
	int data;
	return fence && VkQuery_GetData(VkQueryOf(fence), &data, sizeof(data), 1) == 1;  // D3DGETDATA_FLUSH; S_FALSE
}

// For R_EndFencePending (Store 14020A280).
extern "C" int Vk_R_EndFencePending()
{
	return EndFencePending();
}

// For R_EndFenceBusy (Store 140209DF0).
extern "C" int Vk_R_EndFenceBusy(void *data)
{
	(void)data;
	return EndFencePending();
}

// For R_MarkDrawPending (Store 140209D20).
extern "C" int Vk_R_MarkDrawPending(void *data)
{
	(void)data;
	return g_workerCmds[12].inSize > 0 || EndFencePending();
}

// For R_GenerateGlassVertsNeedsToWait (Store 140209E50).
extern "C" int Vk_R_GenerateGlassVertsNeedsToWait(void *data)
{
	(void)data;
	return g_workerCmds[19].inSize > 0 || g_workerCmds[20].inSize > 0 || EndFencePending();
}

// ---- the video conversion's end --------------------------------------------------------------------------------
// For sub_14021C6D0. Its shaders and its layout are its own (r_video_convert.cpp makes them).
extern "C" void Vk_sub_14021C6D0()
{
	if (!data_1448D0E40.inited)
		return;
	sub_14043AD38(data_1448D0E40.planeY);
	sub_14043AD38(data_1448D0E40.planeU);
	sub_14043AD38(data_1448D0E40.planeV);
	ReleaseTexture(data_1448D0E40.target);
	ReleaseTexture(data_1448D0E40.source);
	ReleaseTexture(data_1448D0E40.readback);
	ReleaseBuffer(data_1448D0E40.vertexBuffer);
	VkVideoConvert_FreeShaders();
	data_1448D0E40.inited = false;
}
