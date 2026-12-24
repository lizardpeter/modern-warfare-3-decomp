// gfx_vk/engine/vk_pipelines.h: which pipelines will be drawn with, known before they are (docs/vulkan.md, "Pipelines").
//
// Three sources say it, and one table and queue (vk_pipeline.cpp) takes from all of them:
//
// - the zones: a material's techniques, their passes and its state words, with the render targets each kind of technique is
//   drawn to, make the pipelines it can be drawn with (VkPipelines_ZoneLoaded);
// - the list of what was drawn in earlier runs of the game, kept in players2\vulkan\pipelines.bin. A pipeline is written
//   there so that it means the same in every run (VkPipelineRecord), and made once its shaders are loaded;
// - the list that comes with the enhanced build (vk_pipelines_shipped.inc), for what the zones don't tell.
//
// Beside them the driver's own cache (VkPipelineCache), one file for each GPU: with it the driver has little left to do.
#pragma once

#include "engine.h"

// A pipeline by content. No padding: records are compared, hashed and stored as bytes.
struct VkPipelineRecord
{
	u64 programs[2][2];            // the vertex and pixel programs' hashes (GfxVkShader::identity); zeros: no pixel shader
	VkPipelineColorBlendAttachmentState blend;  // of every colour target
	u32 polygonMode, depthClip, topologyClass, depthFormat, samples;
	u32 colorCount;
	u32 colorFormats[4];
	u32 wideDraw;                  // GfxVkWideDraw: for a target with HDR's second image, the second of the formats
	GfxVkPixelVariant variant;
	u16 streamCount, attributeCount;
	struct
	{
		u8 location, stream;
		u16 offset;
		u32 format;
	} attributes[GFXVK_VERTEX_ATTRIBUTES];
};
static_assert(sizeof(VkPipelineRecord) == 32 + 32 + 44 + 24 + 4 + 8 * GFXVK_VERTEX_ATTRIBUTES, "no padding");

void VkPipelines_RegisterDvars();
// After VkRenderer_Start: reads the files and starts the threads. samples: the back buffer's. hdr: the first frames will show HDR
// (VkHdr_Expected), which draws the scene with other pipelines; only those of the one in force are made.
void VkPipelines_Start(u32 samples, bool hdr);
// The main thread's, every frame. When HDR goes on or off, asks for what is drawn with from now on.
void VkPipelines_SetHdr(bool hdr);
// Before anything the pipelines are made of is destroyed: ends the threads, and saves. The pipelines stay.
void VkPipelines_Stop();
// A program that wasn't there before was made (any thread's).
void VkPipelines_ShaderMade(const GfxVkShader *shader);
// A zone has loaded, on the thread that loaded it: asks for the pipelines of every material there is now.
void VkPipelines_ZoneLoaded();
// Whether the loading screen should stay a little longer for pipelines the match will want. Asked each time the match
// could start; says yes for r_vkPipelineWait milliseconds at most.
bool VkPipelines_HoldLoading();
// A draw had to make its pipeline or wait for it: noted in the log.
void VkPipelines_DrawWaited(const GfxCmdBufState *state, double milliseconds);

// ---- its parts, for the tests -------------------------------------------------------------------------------------
// False: a pipeline that has no meaning in another run (a shader of the renderer's own).
bool VkPipelineRecord_From(const GfxVkPipeline *pipeline, VkPipelineRecord *record);
// False: a shader isn't loaded, this GPU can't make it, or it isn't a pipeline at all (the record may be from a damaged file).
bool VkPipelineRecord_Resolve(const VkPipelineRecord *record, GfxVkPipelineKey *key, GfxVkPipelineParts *parts);
// The pipelines a material can be drawn with, queued. Returns how many ways there were, some the same.
u32 VkPipelines_QueueMaterial(const Material *material, bool severalModels = false);
