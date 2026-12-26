// gfx_d3d/rb_backend.cpp: the Store build's code, as far as it is reconstructed.
#include <windows.h>

#include "gfx_d3d/rb_backend.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_state.h"
#include "gfx_d3d/r_buffers.h"
#include "qcommon/dvar.h"
#include "qcommon/threads.h"
#include "universal/q_shared.h"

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
	if (!dx.deviceLost)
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
// Ends the frame's scene (when forced, or when the frame being drawn was given up): two end-of-frame steps, EndScene if a
// scene is open, then with a device the per-frame cleanups and the GPU sync step, and the frame the GPU must reach
// next becomes the front end's.
void sub_1401DE540(int force)
{
	if (!force && (!data_144440B80 || !data_144440B80->abortReady))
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

// Store 1401A90B0  gfx_d3d/rb_backend.cpp:6706
// The render thread acknowledges a remote screen update on both sides of the wait.
void RB_CheckSkipRemoteScreenUpdate()
{
	if (data_14442F450)
	{
		data_14442F44C = 1;
		data_14442F44A = true;
		do
			Sys_Sleep(1);
		while (data_14442F450);
		data_14442F44A = false;
		data_14442F44C = 1;
	}
}

// Store 1401AC5D0  gfx_d3d/rb_backend.cpp:6140
// Whether the front end is done with the frame, or has given it up. While it isn't, a remote screen update (the main
// thread drawing by itself) gets the device: the render thread says so and sleeps until the updates end.
int RB_IsFinishReady()
{
	if (data_14418F0F8->finishReady || data_14418F0F8->abortReady)
		return 1;
	RB_CheckSkipRemoteScreenUpdate();
	return 0;
}

// Store 1401A8B10  gfx_d3d/rb_backend.cpp:6129 (the PC version)
// Whether the GPU has passed the last swap's event query; a lost device or no query counts as passed.
int RB_SwapTimeout()
{
	if (!dx.swapFence)
		return 1;
	int data;
	long hr = dx.swapFence->lpVtbl->GetData(dx.swapFence, &data, sizeof(data), 1);  // D3DGETDATA_FLUSH
	if (hr == (long)0x88760868)  // D3DERR_DEVICELOST
		return 1;
	return hr != 1;  // S_FALSE
}

// Store 1401A91A0  gfx_d3d/rb_backend.cpp:5976
// Draws the frame's 3D view, if it has one, updates the cinematic's images and waits for the front end.
void RB_Draw3D()
{
	const GfxBackEndData *data = data_14418F0F8;
	if (data->viewInfoCount)
		RB_Draw3DInternal(&data->viewInfo[data->viewInfoIndex]);
	RB_Cinematic_UpdateFrame2();
	R_ProcessWorkerCmdsWithTimeout(RB_IsFinishReady, 1);
}

// Store 1401ABE20  gfx_d3d/rb_backend.cpp:5933 (also inlined in RB_CallExecuteRenderCommands)
// Each handler advances the list past its command. At the end marker, draw what the 2D batch still holds.
void RB_ExecuteRenderCommandsLoop(const void *cmds)
{
	GfxRenderCommandExecState execState;
	execState.cmd = (const GfxCmdHeader *)cmds;
	while (execState.cmd->id)
		RB_RenderCommandTable[execState.cmd->id](&execState);
	if (data_14418F0CC)
		RB_EndTessSurface();
}

// Store 1401A8F40  gfx_d3d/rb_backend.cpp:6156 (the PC version)
// The frame's second half, for a frame with 2D commands: waits for the front end, and unless the frame was given up
// draws what the views share, runs the 2D commands on the frame buffer from a fresh source state, unbinds the index
// buffer and the vertex streams, and ends the scene.
void RB_CallExecuteRenderCommands()
{
	if (!(data_14418F0F8->frameFlags & 2))
		return;
	R_ProcessWorkerCmdsWithTimeout(RB_IsFinishReady, 1);
	if (!data_14418F0F8->finishReady)
		return;
	if (data_14418F0F8->viewInfoCount || data_14418F0F8->pipInfoCount)
		RB_Draw3DCommon();
	R_InitCmdBufSourceState(&gfxCmdBufSourceState, gfxCmdBufInput, 0);
	gfxCmdBufSourceState.data = data_14418F0F8;
	memset(gfxCmdBufState.vertexShaderConstState, 0,
		sizeof(gfxCmdBufState.vertexShaderConstState) + sizeof(gfxCmdBufState.pixelShaderConstState));
	R_SetRenderTargetSize(&gfxCmdBufSourceState, 1);  // R_RENDERTARGET_FRAME_BUFFER
	R_SetRenderTarget(gfxCmdBufContext, 1);
	RB_InitSceneViewport();
	if (data_14418F0F8->cmds)
		RB_ExecuteRenderCommandsLoop(data_14418F0F8->cmds);
	R_SetIndexBuffer(&gfxCmdBufState.prim, nullptr);
	R_ClearAllStreamSources(&gfxCmdBufState.prim);
	IDirect3DDevice9 *device = (IDirect3DDevice9 *)dx.device;
	device->lpVtbl->EndScene(device);
	dx.inScene = false;
}

// Store 1401ABDA0  gfx_d3d/rb_backend.cpp:5706
// Shows a frame that had 2D commands, and sets the gamma ramp again when one of its dvars changed.
void RB_EndFrame(unsigned int drawType)
{
	if (!(drawType & 2))
		return;
	R_RenderBegin();
	RB_SwapBuffers();
	R_RenderCompleted();
	if (r_gamma->modified || r_ignoreHwGamma->modified || r_blacklevel->modified)
	{
		Dvar_ClearModified(r_gamma);
		Dvar_ClearModified(r_ignoreHwGamma);
		Dvar_ClearModified(r_blacklevel);
		if (!r_ignoreHwGamma->current.enabled)
			R_SetColorMappings();
	}
}

// Store 1401AC720  gfx_d3d/rb_backend.cpp:6348 (the PC version)
// Draws one frame the front end handed over, on the render thread: the 3D views, the 2D commands, then, with the
// front end told it may go on and the last swap past the GPU, the swap. A lost device draws nothing.
void RB_RenderCommandFrame(const GfxBackEndData *data)
{
	data_144190484 = 1;
	if (!R_CheckLostDevice())
	{
		data_144190484 = 0;
		Sys_RenderCompleted();
		R_ProcessWorkerCmdsWithTimeout(RB_SwapTimeout, 1);
		return;
	}
	RB_BeginFrame(data);
	RB_Draw3D();
	RB_CallExecuteRenderCommands();
	unsigned int drawType = data_14418F0F8->finishReady ? data_14418F0F8->frameFlags : 0;
	data_14418F0F8 = nullptr;
	data_144190484 = 0;
	Sys_RenderCompleted();
	R_ProcessWorkerCmdsWithTimeout(RB_SwapTimeout, 1);
	RB_EndFrame(drawType);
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

// Store 1401ADD20  gfx_d3d/rb_backend.cpp:5663 (the PC version)
// Shows the frame: presents it, unless a high resolution screenshot is being taken in tiles (r_glob.renderHiResShot),
// whose tile goes to the encoder instead; the first frame after one gives the shot's surfaces back and isn't shown.
// The video capture sees the frame first. Then an event query marks where the GPU is done with it.
void RB_SwapBuffers()
{
	sub_140217F30();
	if (data_1444324F0)
	{
		sub_140217320((IDirect3DDevice9 *)dx.device, gfxRenderTargets[1].color);
	}
	else if (sub_140217490())
	{
		sub_1402174A0();
	}
	else
	{
		Sleep(1);
		IDirect3DSwapChain9 *swapChain = dx.windows[(int)dx.targetWindowIndex].swapChain;
		long hr = (*(IDirect3DSwapChain9Vtbl **)swapChain)->Present(swapChain, nullptr, nullptr, nullptr, nullptr, 0);
		if (hr < 0 && hr != (long)0x88760868)  // D3DERR_DEVICELOST
			Com_Error(ERR_FATAL, "Direct3DDevice9::Present failed: %s\n", R_ErrorDescription(hr));
	}
	dx.swapFence = data_144435AF8[(unsigned int)data_144435BF8];
	data_144435BF8 = (data_144435BF8 + 1) & 31;
	dx.swapFence->lpVtbl->Issue(dx.swapFence, 1);  // D3DISSUE_END
	sub_1401DDF80(dx.swapFence);
	data_14419D150->used = 0;
}

// Store 1401B00F0  gfx_d3d (PC)
// Marks where the GPU is with the event query sub_1401FBB40 waits for.
void sub_1401B00F0()
{
	data_144435C48->lpVtbl->Issue(data_144435C48, 1);  // D3DISSUE_END
	data_144435C50 = true;
}

// Store 1401FBB40  gfx_d3d (PC)
// Waits, busy, until the GPU has reached sub_1401B00F0's mark, if one is out; a lost device ends the wait.
void sub_1401FBB40()
{
	if (!data_144435C50)
		return;
	while (data_144435C48->lpVtbl->GetData(data_144435C48, nullptr, 0, 1) == 1)  // D3DGETDATA_FLUSH; S_FALSE
	{
		if (!data_144435C50)
			return;
	}
	data_144435C50 = false;
}
