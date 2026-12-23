// gfx_d3d/r_rendertarget.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_rendertarget.h"
#include "gfx_d3d/r_image.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_buffers.h"
#include "qcommon/dvar.h"
#include "universal/q_shared.h"

#include <string.h>

// The depth-stencil surface the post effect targets share: the scene's own without multisampling, otherwise one more
// made once (R_AssignSingleSampleDepthStencilSurface, r_rendertarget.cpp:649).
static inline IDirect3DSurface9 *R_AssignSingleSampleDepthStencilSurface()
{
	IDirect3DSurface9 *surface = dx.singleSampleDepthStencilSurface;
	if (!surface && dx.multiSampleType == 0)
	{
		surface = gfxRenderTargets[1].depthStencil;
		dx.singleSampleDepthStencilSurface = surface;
	}
	if (surface)
	{
		(*(IUnknownVtbl **)surface)->AddRef(surface);
	}
	else
	{
		int width = data_144432668;
		int height = data_14443266C;
		IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
		long hr = device->lpVtbl->CreateDepthStencilSurface(device, width, height, dx.depthStencilFormat, 0, 0, 0,
			&dx.singleSampleDepthStencilSurface, nullptr);
		if (hr < 0)
			Com_Error(ERR_FATAL, "Couldn't create a %i x %i depth-stencil surface: %s\n", width, height,
				R_ErrorDescription(hr));
	}
	return dx.singleSampleDepthStencilSurface;
}

// Store 1401F5C50  gfx_d3d/r_rendertarget.cpp:877 (the PC version)
// A render target image the size of the display, the scene, or the scene's width by the display's height, each
// halved picmip times; one used as a colour target gets the shared depth-stencil surface.
void R_InitFullscreenRenderTargetImage(int imageProgType, FullscreenType screenType, unsigned char picmip, int format,
	int usage, GfxRenderTarget *renderTarget)
{
	int width = (screenType == FULLSCREEN_DISPLAY ? data_144432668 : data_144432660) >> picmip;
	int height = (screenType == FULLSCREEN_SCENE ? data_144432664 : data_14443266C) >> picmip;
	R_InitRenderTargetImage(imageProgType, width > 1 ? width : 1, height > 1 ? height : 1, format, usage, renderTarget);
	if (usage == 1)
		renderTarget->depthStencil = R_AssignSingleSampleDepthStencilSurface();
}

// Store 1401F5D90  gfx_d3d/r_rendertarget.cpp:836 (the PC version)
// A render target's image and its surface, as the depth-stencil surface for usage 0 and the colour surface otherwise.
void R_InitRenderTargetImage(int imageProgType, unsigned short width, unsigned short height, int format, int usage,
	GfxRenderTarget *renderTarget)
{
	GfxImage *image = Image_AllocProg(imageProgType, 6, 0);
	renderTarget->image = image;
	Image_SetupRenderTarget(image, width, height, format, data_14055FBA0[(int)(renderTarget - gfxRenderTargets)]);
	IDirect3DSurface9 *surface = Image_GetSurface(renderTarget->image);
	if (usage)
		renderTarget->color = surface;
	else
		renderTarget->depthStencil = surface;
	renderTarget->width = width;
	renderTarget->height = height;
}

// Store 1401F5BC0  gfx_d3d/r_rendertarget.cpp:526 (the PC version)
// The scene's depth format: a float depth buffer (D24FS8) if the adapter has it with these targets, else D24S8.
unsigned int R_GetDepthStencilFormat(unsigned int renderTargetFormat)
{
	if (dx.d3d9->lpVtbl->CheckDeviceFormat(dx.d3d9, dx.adapterIndex, 1, 0x16, 2, 1, 0x53) >= 0  // DEPTHSTENCIL, SURFACE
		&& dx.d3d9->lpVtbl->CheckDepthStencilMatch(dx.d3d9, dx.adapterIndex, 1, 0x16, renderTargetFormat, 0x53) >= 0)
		return 0x53;
	return 0x4B;
}

static inline void R_AddRefSurface(IDirect3DSurface9 *surface)
{
	if (surface)
		(*(IUnknownVtbl **)surface)->AddRef(surface);
}

// A render target that is another one (R_ShareRenderTarget, r_rendertarget.cpp:607).
static inline void R_ShareRenderTarget(int from, int to)
{
	gfxRenderTargets[to] = gfxRenderTargets[from];
	R_AddRefSurface(gfxRenderTargets[to].color);
	R_AddRefSurface(gfxRenderTargets[to].depthStencil);
}

// Store 1401F6250  gfx_d3d/r_rendertarget.cpp:957 (the PC version)
// A column of tileCount square shadow maps. A depth texture is drawn with a colour surface nobody reads (format NULL);
// a colour texture with a depth surface of its own.
void R_InitShadowmapRenderTarget(int imageProgType, unsigned short tileRes, unsigned short tileCount,
	GfxRenderTarget *renderTarget)
{
	unsigned short width = tileRes;
	unsigned short height = tileRes * tileCount;
	int usage = data_14442F430 != 2;
	R_InitRenderTargetImage(imageProgType, width, height, data_14442F428, usage, renderTarget);
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	if (usage)
	{
		long hr = device->lpVtbl->CreateDepthStencilSurface(device, width, height, data_14442F42C, 0, 0, 0,
			&renderTarget->depthStencil, nullptr);
		if (hr < 0)
			Com_Error(ERR_FATAL, "Couldn't create a %i x %i depth-stencil surface: %s\n", width, height,
				R_ErrorDescription(hr));
	}
	else
	{
		long hr = device->lpVtbl->CreateRenderTarget(device, width, height, data_14442F42C, 0, 0, 0, &renderTarget->color,
			nullptr);
		if (hr < 0)
			Com_Error(ERR_FATAL, "Couldn't create a %i x %i render target surface: %s\n", width, height,
				R_ErrorDescription(hr));
	}
}

// Store 1401F5E40  gfx_d3d/r_rendertarget.cpp:1769 (the PC version)
// Every render target, by its number: the swap chain's back buffer (1) with the scene's multisampled depth, drawn to
// directly as the scene (2); its resolved copy (4, and 3 the same); with r_floatz the scene's depth as R32F (5); the
// post effects' ping pong (6, 7) and results (8, 9); the saved screen (0); the sun's and the spot lights' shadow maps
// (10, 11); and with ambient occlusion three at half size (12-14). Minimal resources: the back buffer alone.
void R_InitRenderTargets()
{
	GfxRenderTarget *frameBuffer = &gfxRenderTargets[1];
	frameBuffer->width = data_144432668;
	frameBuffer->height = data_14443266C;
	frameBuffer->image = nullptr;
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	long hr = device->lpVtbl->GetSwapChain(device, 0, &dx.windows[0].swapChain);
	if (hr < 0)
		Com_Error(ERR_FATAL, "Couldn't get an interface to the swap chain: %s\n", R_ErrorDescription(hr));
	device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->GetBackBuffer(device, 0, 0, 0, &frameBuffer->color);  // D3DBACKBUFFER_TYPE_MONO
	if (g_allocateMinimalResources)
	{
		frameBuffer->depthStencil = nullptr;
	}
	else
	{
		int width = data_144432668;
		int height = data_14443266C;
		device = (IDirect3DDevice9 *)dx.device;
		hr = device->lpVtbl->CreateDepthStencilSurface(device, width, height, dx.depthStencilFormat, dx.multiSampleType,
			dx.multiSampleQuality, 0, &frameBuffer->depthStencil, nullptr);
		if (hr < 0)
			Com_Error(ERR_FATAL, "Couldn't create a %i x %i depth-stencil surface: %s\n", width, height,
				R_ErrorDescription(hr));
	}
	R_ShareRenderTarget(1, 2);
	D3DSURFACE_DESC desc;
	(*(IDirect3DSurface9Vtbl **)frameBuffer->color)->GetDesc(frameBuffer->color, &desc);
	if (g_allocateMinimalResources)
		return;

	R_InitFullscreenRenderTargetImage(7, FULLSCREEN_SCENE, 0, desc.Format, 1, &gfxRenderTargets[4]);
	if (r_floatz->current.enabled)
		R_InitFullscreenRenderTargetImage(2, FULLSCREEN_SCENE, 0, 0x72, 1, &gfxRenderTargets[5]);  // D3DFMT_R32F
	R_ShareRenderTarget(4, 3);
	R_InitRenderTargetImage(8, data_144432668 > 1 ? data_144432668 : 1, data_14443266C > 1 ? data_14443266C : 1,
		desc.Format, 2, &gfxRenderTargets[0]);
	R_InitShadowmapRenderTarget(0, data_144432672, 2, &gfxRenderTargets[10]);
	R_InitShadowmapRenderTarget(1, data_144432670, 4, &gfxRenderTargets[11]);
	if (r_ssaoStrength->current.integer)
	{
		R_InitFullscreenRenderTargetImage(13, FULLSCREEN_SCENE, 1, desc.Format, 1, &gfxRenderTargets[12]);
		R_InitFullscreenRenderTargetImage(14, FULLSCREEN_SCENE, 1, desc.Format, 1, &gfxRenderTargets[13]);
		R_InitFullscreenRenderTargetImage(15, FULLSCREEN_SCENE, 1, 0x72, 1, &gfxRenderTargets[14]);
	}
	R_InitFullscreenRenderTargetImage(3, FULLSCREEN_SCENE, 0, desc.Format, 1, &gfxRenderTargets[8]);
	R_InitFullscreenRenderTargetImage(4, FULLSCREEN_SCENE, 0, desc.Format, 1, &gfxRenderTargets[9]);
	R_InitFullscreenRenderTargetImage(5, FULLSCREEN_SCENE, 0, desc.Format, 1, &gfxRenderTargets[6]);
	R_InitFullscreenRenderTargetImage(6, FULLSCREEN_SCENE, 0, desc.Format, 1, &gfxRenderTargets[7]);
}

// Store 1401F6360  gfx_d3d/r_rendertarget.cpp:1787 (the PC version)
void R_ShutdownRenderTargets()
{
	for (int i = 0; i < 15; ++i)
	{
		GfxRenderTarget *renderTarget = &gfxRenderTargets[i];
		if (renderTarget->color)
			(*(IUnknownVtbl **)renderTarget->color)->Release(renderTarget->color);
		if (renderTarget->depthStencil)
			(*(IUnknownVtbl **)renderTarget->depthStencil)->Release(renderTarget->depthStencil);
		if (renderTarget->image)
			Image_Release((GfxImage *)renderTarget->image);
	}
	memset(gfxRenderTargets, 0, 15 * sizeof(GfxRenderTarget));
	dx.singleSampleDepthStencilSurface = nullptr;
}
