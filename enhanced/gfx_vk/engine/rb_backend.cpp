// Vulkan's versions of gfx_d3d/rb_backend.cpp's functions (engine.h): the render thread's frame, its copies and the gamma ramp.
//
// Vulkan has no scene to begin or end: a frame starts by itself with its first use (VkRecording) and ends as it is shown.
// dx.inScene stays the engine's own record.

#include <string.h>

#include "engine.h"
#include "vk_hdr.h"
#include "r_latency.h"
#include "vk_platform.h"
#include "window.h"
#include "gfx_d3d/r_buffers.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/rb_backend.h"
#include "qcommon/dvar.h"

// For RB_SwapTimeout (Store 1401A8B10).
extern "C" int Vk_RB_SwapTimeout()
{
	if (!dx.swapFence)
		return 1;
	int data;
	return VkQuery_GetData(VkQueryOf(dx.swapFence), &data, sizeof(data), 1) != 1;
}

// For RB_BeginFrame (Store 1401A8B60).
extern "C" void Vk_RB_BeginFrame(const GfxBackEndData *data)
{
	if (data->frameFlags & 2)
		Vk_LatencyTaken(data->endSwapFrame);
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
	sub_1401BC8F0();
	sub_1401C2DB0(0);
	data_14418F0C8 = 0;
	data_14418F0CC = 0;
}

// For sub_1401DE540.
extern "C" void Vk_sub_1401DE540(int force)
{
	if (!force && (!data_144440B80 || !data_144440B80->abortReady))
		return;
	sub_1401F3630();
	sub_1401F5560();
	dx.inScene = false;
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

static const GfxCmdHeader *NextCommand(const GfxCmdHeader *cmd)
{
	return (const GfxCmdHeader *)((const char *)cmd + cmd->byteCount);
}

// For RB_SaveScreenCmd (Store 1401ACC60).
extern "C" void Vk_RB_SaveScreenCmd(GfxRenderCommandExecState *execState)
{
	const GfxCmdHeader *cmd = execState->cmd;
	if (data_14418F0CC)
		RB_EndTessSurface();
	const int *slot = (const int *)(cmd + 1);
	if (data_144431D48[*slot] != gfxCmdBufSourceState.sceneTime)
		sub_1401B0120(gfxCmdBufContext, gfxRenderTargets[0].image);
	data_144431D48[*slot] = gfxCmdBufSourceState.sceneTime;
	execState->cmd = NextCommand(execState->cmd);
}

// For sub_1401B0120 (r_state.cpp): the render target in force, copied into an image.
extern "C" void Vk_sub_1401B0120(GfxCmdBufContext context, const GfxImage *image)
{
	VkTexture *to = VkTextureOf(Image_GetSurface(image));
	VkTexture_StretchRect(VkTextureOf(gfxRenderTargets[context.state->renderTargetId].color), nullptr, to, nullptr, 2);
	VkTexture_Release(to);
}

// For RB_SetGammaRamp (Store 1401ACFA0).
extern "C" void Vk_RB_SetGammaRamp(const unsigned short *ramp)
{
	D3DGAMMARAMP gamma;
	memcpy(gamma.red, ramp, sizeof(gamma.red));
	memcpy(gamma.green, ramp, sizeof(gamma.green));
	memcpy(gamma.blue, ramp, sizeof(gamma.blue));
	VkRenderer_SetGammaRamp(&gamma);
}

// For RB_CallExecuteRenderCommands (Store 1401A8F40).
extern "C" void Vk_RB_CallExecuteRenderCommands()
{
	if (!(data_14418F0F8->frameFlags & 2))
		return;
	R_ProcessWorkerCmdsWithTimeout(RB_IsFinishReady, 1);
	if (!data_14418F0F8->finishReady)
		return;
	const bool scene = data_14418F0F8->viewInfoCount || data_14418F0F8->pipInfoCount;
	if (scene)
		RB_Draw3DCommon();
	VkHdr_EndScene(scene);
	R_InitCmdBufSourceState(&gfxCmdBufSourceState, gfxCmdBufInput, 0);
	gfxCmdBufSourceState.data = data_14418F0F8;
	memset(gfxCmdBufState.vertexShaderConstState, 0,
		sizeof(gfxCmdBufState.vertexShaderConstState) + sizeof(gfxCmdBufState.pixelShaderConstState));
	R_SetRenderTargetSize(&gfxCmdBufSourceState, 1);  // R_RENDERTARGET_FRAME_BUFFER
	R_SetRenderTarget(gfxCmdBufContext, 1);
	RB_InitSceneViewport();
	if (data_14418F0F8->cmds)
	{
		GfxRenderCommandExecState execState;
		execState.cmd = (const GfxCmdHeader *)data_14418F0F8->cmds;
		while (execState.cmd->id)
			RB_RenderCommandTable[execState.cmd->id](&execState);
		if (data_14418F0CC)
			RB_EndTessSurface();
	}
	gfxCmdBufState.prim.indexBuffer = nullptr;
	R_ClearAllStreamSources(&gfxCmdBufState.prim);
	dx.inScene = false;
}

// For RB_RenderCommandFrame (Store 1401AC720).
// Without the original's wait, before it shows the frame, for the GPU to finish the last one (RB_SwapTimeout). Direct3D's
// driver had given the GPU most of the frame's work by then; Vulkan gives it all with the present, so the GPU would stand still
// from the end of one frame until this thread noticed, up to a millisecond, and the frame's input would age (bugs.tsv B0060).
// How far the GPU may fall behind is decided where a frame starts, before it reads its input (r_latency.cpp).
extern "C" void Vk_RB_RenderCommandFrame(const GfxBackEndData *data)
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
	const unsigned int drawType = data_14418F0F8->finishReady ? data_14418F0F8->frameFlags : 0;
	data_14418F0F8 = nullptr;
	data_144190484 = 0;
	Sys_RenderCompleted();
	RB_EndFrame(drawType);
	// A frame the front end gave up, or without 2D commands, isn't shown. Direct3D's driver gave the GPU such work when it
	// had gathered enough; here nothing else would, and the main thread may be waiting for an event in it (sub_1401DE540).
	VkFrame_Submit();
	Vk_LatencyDone();
}

// For RB_StretchRawCmd (Store 1401ADBA0).
extern "C" void Vk_RB_StretchRawCmd(GfxRenderCommandExecState *execState)
{
	const GfxCmdStretchRaw *cmd = (const GfxCmdStretchRaw *)execState->cmd;
	RECT destRect;
	destRect.left = cmd->x;
	destRect.top = cmd->y;
	destRect.right = cmd->x + cmd->w;
	destRect.bottom = cmd->y + cmd->h;
	VkTextureParms parms = {};
	parms.width = cmd->cols;
	parms.height = cmd->rows;
	parms.depth = parms.levels = 1;
	parms.d3dFormat = 0x16;  // X8R8G8B8
	const bool any = cmd->cols > 0 && cmd->rows > 0;
	unsigned int *texels = any ? (unsigned int *)GfxVkPlatform_Alloc((unsigned long long)cmd->cols * cmd->rows * 4) : nullptr;
	VkTexture *texture = texels ? VkTexture_Create(&parms) : nullptr;
	if (texture)
	{
		const unsigned char *source = cmd->data;
		const size_t count = (size_t)cmd->cols * cmd->rows;
		for (size_t i = 0; i < count; i++, source += 4)
			texels[i] = (unsigned int)source[3] << 24 | source[0] << 16 | source[1] << 8 | source[2];
		if (VkTexture_Write(texture, 0, 0, 0, 0, 0, cmd->cols, cmd->rows, 1, texels, cmd->cols * 4, cmd->cols * cmd->rows * 4))
			VkTexture_StretchRect(texture, nullptr, VkTextureOf(gfxRenderTargets[1].color), &destRect, 2);
		VkTexture_Release(texture);
	}
	GfxVkPlatform_Free(texels);
	execState->cmd = NextCommand(execState->cmd);
}

// ---- showing the frame -------------------------------------------------------------------------------------
// For RB_SwapBuffers (Store 1401ADD20). Without the original's Sleep(1) before each present (bugs.tsv B0040).
extern "C" void Vk_RB_SwapBuffers()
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
		VkFrame_Present();
	}
	dx.swapFence = data_144435AF8[(unsigned int)data_144435BF8];
	data_144435BF8 = (data_144435BF8 + 1) & 31;
	VkQuery_Issue(VkQueryOf(dx.swapFence), 1);  // D3DISSUE_END
	sub_1401DDF80(dx.swapFence);
	data_14419D150->used = 0;
	Vk_LatencyDone();
}

// For sub_140217320 (mjpeg/mjpeg.cpp): a frame of a high resolution screenshot, resolved, read back and handed to the encoder's
// thread, which is done with it when this returns.
extern "C" void Vk_sub_140217320(IDirect3DDevice9 *, IDirect3DSurface9 *surface)
{
	VkTexture *from = VkTextureOf(surface);
	const u32 width = from->image.extent.width, height = from->image.extent.height;
	if (!data_1448CD4E0)
	{
		VkTextureParms parms = {};
		parms.width = width;
		parms.height = height;
		parms.depth = parms.levels = 1;
		parms.d3dFormat = from->d3dFormat;
		parms.pool = 2;  // D3DPOOL_SYSTEMMEM
		data_1448CD4E0 = (IDirect3DSurface9 *)VkTexture_Create(&parms);
		parms.pool = 0;
		parms.usage = 1;  // D3DUSAGE_RENDERTARGET
		data_1448CD4E8 = (IDirect3DSurface9 *)VkTexture_Create(&parms);
	}
	VkTexture *frame = VkTextureOf(data_1448CD4E0), *resolved = VkTextureOf(data_1448CD4E8);
	if (!frame || !resolved)
		return;
	if (from->image.samples != VK_SAMPLE_COUNT_1_BIT)
	{
		if (!VkTexture_StretchRect(from, nullptr, resolved, nullptr, 0))  // D3DTEXF_NONE
			return;
		from = resolved;
	}
	u32 rowPitch, slicePitch;
	u8 *texels = VkTexture_Lock(frame, 0, 0, &rowPitch, &slicePitch);
	if (!texels)
		return;
	VkTexture_ReadBack(from, texels, rowPitch);
	data_1448CD4F8 = texels;
	ReleaseSemaphore((HANDLE)data_1448CD4D0, 1, nullptr);
	WaitForSingleObject((HANDLE)data_1448CD4D8, 0xFFFFFFFF);
	VkTexture_Unlock(frame, 0, 0, false);
}

// For sub_1402174A0.
extern "C" void Vk_sub_1402174A0()
{
	VkTexture_Release(VkTextureOf(data_1448CD4E0));
	data_1448CD4E0 = nullptr;
	VkTexture_Release(VkTextureOf(data_1448CD4E8));
	data_1448CD4E8 = nullptr;
}
