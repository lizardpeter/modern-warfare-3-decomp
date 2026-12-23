// gfx_d3d/r_rendertarget.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_rendertarget.h"
#include "gfx_d3d/r_image.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_buffers.h"
#include "universal/q_shared.h"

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
