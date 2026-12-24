// gfx_vk/engine/vk_latch.h: the late latch in the renderer (P0049; docs/vulkan.md, "The late latch").
//
// The frame's draws read their matrices from constant registers in the upload ring, each shader where its pass's arguments
// put them. So where a register gets a code matrix that ends in the scene's clip or view space, or starts from it, is known as
// it is set. Those places are listed as the frame is recorded, and turned in the ring, after everything is recorded, by a
// compute shader that runs ahead of the scene (enhanced/gfx_vk/shaders/latch_patch.comp). The draws, their shaders and their
// pipelines are the same with the latch and without it.
#pragma once

#include "engine.h"
#include "enhanced/camera_latch.h"

struct GfxBackEndData;

struct VkLatchState
{
	const GfxViewParms *viewParms;  // the latched scene's, from VkLatch_BeginScene to the frame's end; null: no scene is
	bool billboards;                // what is drawn in clip space now was placed there through the scene's camera on the CPU
	bool still;                     // the next draw's sprites belong to the player's weapon, whatever its registers say
};
extern VkLatchState vkLatch;  // the render thread's

// With the renderer (VkRenderer_Start and _Stop). Failing to start isn't an error: the log says so, and nothing is latched.
void VkLatch_Start();
void VkLatch_Stop();
void VkLatch_RegisterDvars();

// The frame's scene is about to be drawn, its shadow maps are.
void VkLatch_BeginScene(const GfxBackEndData *data, const GfxViewParms *viewParms);
// Right before the frame, or a part of it (VkFrame_Flush), is given to the GPU: the camera is turned now, or the last counts
// go along for the GPU.
void VkLatch_Submitting(bool last);
// The frame goes on in another command buffer.
void VkLatch_Flushed(VkCommandBuffer commands);

// What a camera matrix in registers needs: 0 none, or a CameraLatchMatrix and how it goes with the rows.
enum : u32
{
	VKLATCH_MIXED = 4,   // the camera's side is down the columns: the rows are mixed
	VKLATCH_CAMERA = 8,  // set in every kind but 0
};
u32 VkLatch_MatrixKind(const GfxCmdBufSourceState *source, u32 codeConst, u32 firstRow, u32 rowCount);
// Whether indices about to be drawn are a sprite's that moves with the player's weapon (CAMERA_LATCH_WEAPON_MARK).
bool VkLatch_IsWeaponSprite(const GfxBackEndData *data, const unsigned short *indices);
// `rowCount` registers from `offset` (bytes, in the frame's upload ring) are to be turned before the scene is drawn. False: no
// room.
bool VkLatch_Patch(VkDeviceSize offset, u32 rowCount, u32 kind);
