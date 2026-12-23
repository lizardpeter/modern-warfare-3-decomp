// gfx_d3d/rb_backend.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/rb_backend.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_state.h"
#include "qcommon/dvar.h"

#include <string.h>

// Store 1401D7100  gfx_d3d (IW4 PC's R_CheckDvarModified)
bool R_CheckDvarModified(const dvar_t *dvar)
{
	if (!dvar->modified)
		return false;
	Dvar_ClearModified(dvar);
	return true;
}

// Store 1401A8B60  gfx_d3d/rb_backend.cpp:5479 (the PC version)
// Starts a back-end frame: the frame's data, the frame count (not during hi-res shots), the texture filters again
// when one of their dvars changed (the first change found is cleared; the rest wait for the next frame),
// r_scaleViewport's value for the frame, BeginScene, and empty dynamic buffers and 2D batch. A command-only frame
// just takes the data.
void RB_BeginFrame(const GfxBackEndData *data)
{
	if (!(data->frameFlags & 1))
	{
		data_14418F0F8 = data;
		return;
	}
	if (!data_1444324F0)
		++data_14442F454;
	data_14418F0F8 = data;
	if (!dx.stopUpdatingSamplers)
	{
		if (R_CheckDvarModified(r_texFilterAnisoMax) || R_CheckDvarModified(r_texFilterDisable)
			|| R_CheckDvarModified(r_texFilterAnisoMin) || R_CheckDvarModified(r_texFilterMipMode)
			|| R_CheckDvarModified(r_texFilterMipBias))
			R_SetTexFilter();
		data_14418F160 = r_scaleViewport->current.value;
	}
	dx.inScene = true;
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->BeginScene(device);
	sub_1401BC8F0();
	sub_1401C2DB0(0);
	data_14418F0C8 = 0;
	data_14418F0CC = 0;
}

// Store 1401DE540  gfx_d3d (PC)
// Ends the frame's scene (when forced, or when the frame being drawn says so): two end-of-frame steps, EndScene if a
// scene is open, then with a device the per-frame cleanups and the GPU sync step, and the frame the GPU must reach
// next becomes the front end's.
void sub_1401DE540(int force)
{
	if (!force && (!data_144440B80 || !data_144440B80->endScene))
		return;
	sub_1401F3630();
	sub_1401F5560();
	if (dx.inScene)
	{
		IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
		device->lpVtbl->EndScene(device);
		dx.inScene = false;
	}
	if (!dx.device)
		return;
	sub_1401FBB30();
	sub_1401FBB40();
	sub_1401B00F0();
	sub_1401FBB40();
	sub_1401FBB80();
	sub_1401E04D0();
	data_144435C9C = g_frontEndSwapFrame;
	g_gpuSwapFrame = g_frontEndSwapFrame;
}

// Store 1401ACC60  gfx_d3d/rb_backend.cpp:3865 (the PC version)
// Copies the screen so far into the saved screen target's image, unless the command's slot has this scene time's.
void RB_SaveScreenCmd(GfxRenderCommandExecState *execState)
{
	const GfxCmdHeader *cmd = execState->cmd;
	if (data_14418F0CC)
		RB_EndTessSurface();
	const int *slot = (const int *)(cmd + 1);
	if (data_144431D48[*slot] != gfxCmdBufSourceState.sceneTime)
	{
		GfxCmdBufContext context = gfxCmdBufContext;
		IDirect3DSurface9 *surface = Image_GetSurface(gfxRenderTargets[0].image);
		IDirect3DDevice9 *device = context.state->prim.device;
		device->lpVtbl->StretchRect(device, gfxRenderTargets[context.state->renderTargetId].color, nullptr, surface, nullptr,
			2);  // D3DTEXF_LINEAR
		(*(IUnknownVtbl **)surface)->Release(surface);
	}
	data_144431D48[*slot] = gfxCmdBufSourceState.sceneTime;
	execState->cmd = (const GfxCmdHeader *)((const char *)execState->cmd + execState->cmd->byteCount);
}

// Store 1401ACFA0  gfx_d3d/rb_backend.cpp:3824 (the PC version)
void RB_SetGammaRamp(const unsigned short *ramp)
{
	D3DGAMMARAMP gamma;
	memcpy(gamma.red, ramp, sizeof(gamma.red));
	memcpy(gamma.green, ramp, sizeof(gamma.green));
	memcpy(gamma.blue, ramp, sizeof(gamma.blue));
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->SetGammaRamp(device, dx.targetWindowIndex, 0, &gamma);  // D3DSGR_NO_CALIBRATION
}

// Store 1401ADBA0  gfx_d3d/rb_backend.cpp:1389 (the PC version, RB_StretchRaw inlined)
// Copies the command's picture (RGBA bytes) into a temporary X8R8G8B8 surface and stretches that over the back
// buffer's rectangle. Nothing is drawn when the surface can't be made.
void RB_StretchRawCmd(GfxRenderCommandExecState *execState)
{
	const GfxCmdStretchRaw *cmd = (const GfxCmdStretchRaw *)execState->cmd;
	int cols = cmd->cols;
	int rows = cmd->rows;
	const unsigned char *source = cmd->data;
	RECT destRect;
	destRect.left = cmd->x;
	destRect.top = cmd->y;
	destRect.right = cmd->x + cmd->w;
	destRect.bottom = cmd->y + cmd->h;
	IDirect3DSurface9 *surface;
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	if (device->lpVtbl->CreateOffscreenPlainSurface(device, cols, rows, 0x16, 0, &surface, nullptr) >= 0)  // X8R8G8B8, DEFAULT
	{
		D3DLOCKED_RECT locked;
		(*(IDirect3DSurface9Vtbl **)surface)->LockRect(surface, &locked, nullptr, 0x2000);  // D3DLOCK_DISCARD
		unsigned int *dest = (unsigned int *)locked.pBits;
		int skip = locked.Pitch - cols * 4;
		for (int row = 0; row < rows; ++row)
		{
			for (int col = 0; col < cols; ++col)
			{
				*dest++ = source[3] << 24 | source[0] << 16 | source[1] << 8 | source[2];
				source += 4;
			}
			dest = (unsigned int *)((char *)dest + skip);
		}
		(*(IDirect3DSurface9Vtbl **)surface)->UnlockRect(surface);
		device = (IDirect3DDevice9 *)dx.device;
		device->lpVtbl->StretchRect(device, surface, nullptr, gfxRenderTargets[1].color, &destRect, 2);  // D3DTEXF_LINEAR
		(*(IUnknownVtbl **)surface)->Release(surface);
	}
	execState->cmd = (const GfxCmdHeader *)((const char *)execState->cmd + execState->cmd->byteCount);
}
