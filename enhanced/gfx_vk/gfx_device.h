// gfx_vk/gfx_device.h: the device the renderer draws with, on Vulkan.
//
// In the original, the renderer draws through Direct3D 9's IDirect3DDevice9 (dx.device, Store 1444326C0, and the
// copies its backend keeps), calling it inline wherever it needs to (analysis/iw5mp_ship/renderer, docs/vulkan.md).
// This is the device for Vulkan: the operations those calls perform, recorded straight into a Vulkan command buffer.
// The enhanced versions of the functions on the Direct3D boundary call it in place of Direct3D (docs/vulkan.md,
// "The seam"). Ported from the Black Ops 3 repo's GfxDevice (written there for Direct3D 11's binding model); Direct3D
// 9 maps onto it: a vertex declaration is a vertex layout, SetStreamSource and SetIndices the vertex and index
// buffers, s0-s15 samplers and textures, each stage's float constant registers one constant block, the render states
// the blend, depth-stencil and rasterizer state objects.
//
// It keeps what Direct3D kept for the game and Vulkan does not: what is bound. State changes only mark what
// changed; a draw or dispatch builds what it needs from the marks (a pipeline looked up by the state in force,
// descriptor sets for the stages whose bindings changed, the render pass when the targets changed).
#pragma once

#include "vk_device.h"

enum GfxVkStage : u32
{
	GFXVK_VS,
	GFXVK_PS,
	GFXVK_GS,
	GFXVK_HS,
	GFXVK_DS,
	GFXVK_GRAPHICS_STAGES,
	GFXVK_CS = GFXVK_GRAPHICS_STAGES,
	GFXVK_STAGES,
};

// Where a shader's registers live in its stage's descriptor set. A graphics stage's set number is its GfxVkStage;
// a compute shader uses set 0. The shader conversion (docs/vulkan.md, "Shaders") writes its SPIR-V to this.
enum
{
	GFXVK_CONSTANT_SLOTS = 16,     // b0-b15 -> bindings 0-15, uniform buffers
	GFXVK_SAMPLER_SLOTS = 16,      // s0-s15 -> bindings 16-31
	GFXVK_RESOURCE_SLOTS = 64,     // t0-t63 -> bindings 32-95: sampled images, read-only storage buffers
	GFXVK_UNORDERED_SLOTS = 8,     // u0-u7  -> bindings 96-103: storage images and buffers
	GFXVK_BINDING_SAMPLER = 16,
	GFXVK_BINDING_RESOURCE = 32,
	// t16-t31 of a pixel shader converted from Direct3D 9 (sm3_spirv.h): the texture at s0-s15 when it has a depth
	// format, which Direct3D 9 compares with instead of reading. The device fills them from SetTexture's s0-s15.
	GFXVK_BINDING_DEPTH = GFXVK_BINDING_RESOURCE + 16,
	GFXVK_BINDING_UNORDERED = 96,
	GFXVK_BINDINGS = 104,
	GFXVK_VERTEX_STREAMS = 8,
	GFXVK_VERTEX_ATTRIBUTES = 16,
};

struct GfxVkShaderBinding
{
	u32 binding;
	VkDescriptorType type;
	// sampled images: the kind of view the shader declares, which an unbound slot must have too. Left out (1D, which
	// no shader here uses) it is 2D.
	VkImageViewType viewType;
};

// What Direct3D 9 does to a pixel shader's results, or inside its texture reads, by render state, and Vulkan leaves to
// the shader. Shaders converted from Direct3D 9 (sm3_spirv.h) take it as specialization constants, so it is part of the
// pipeline; other shaders ignore it.
struct GfxVkPixelVariant
{
	u32 alphaFunc;             // VkCompareOp (D3DRS_ALPHAFUNC - 1); VK_COMPARE_OP_ALWAYS: no alpha test
	u32 alphaRef;              // D3DRS_ALPHAREF, 0-255
	u32 alphaMax;              // the largest value of the colour target's alpha: 255 for 8 bits; 0 for a float target
	u32 srgbWrite;             // D3DRS_SRGBWRITEENABLE, for a target that isn't viewed through an sRGB format
	u32 depthTextures;         // bit n: the texture at s<n> has a depth format, so reading it compares (its sampler
	                           // must have compareEnable, VK_COMPARE_OP_LESS_OR_EQUAL). The device sets this itself,
	                           // from the textures bound.
	u32 wide;                  // the target has a second image (gfx_wide.h), which gets the colour uncut: 1 as it is, 2 with
	                           // the sRGB curve. The device sets this itself too.
};

// Immutable after shader creation. Dynamic offsets are bound in slot order.
// Image indices preserve declaration order, including the extra SM3 depth views.
struct GfxVkBindingIndex
{
	u32 dynamic;
	u32 imageCount;
	u8 images[GFXVK_BINDINGS];

	void Build(const GfxVkShaderBinding *bindings, u32 count)
	{
		static_assert(GFXVK_BINDINGS <= 256 && GFXVK_CONSTANT_SLOTS <= 32);
		dynamic = imageCount = 0;
		for (u32 i = 0; i < count; ++i)
		{
			const GfxVkShaderBinding &b = bindings[i];
			if (b.type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC && b.binding < GFXVK_CONSTANT_SLOTS)
				dynamic |= 1u << b.binding;
			if (b.type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE || b.type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE)
				images[imageCount++] = (u8)i;
		}
	}

	u32 Offsets(const VkDeviceSize *source, u32 *dest) const
	{
		u32 count = 0;
		for (u32 slots = dynamic; slots; slots &= slots - 1)
			dest[count++] = (u32)source[__builtin_ctz(slots)];
		return count;
	}
};

struct GfxVkShader
{
	u32 id;                        // unique for the life of the process: what pipeline keys hold
	u64 identity[2];               // the same in every run of the game (engine/vk_pipelines.h); zeros: it has none
	GfxVkStage stage;
	VkShaderModule module;
	VkDescriptorSetLayout setLayout;
	u32 bindingCount;
	GfxVkShaderBinding bindings[GFXVK_BINDINGS];
	GfxVkBindingIndex index;
	u32 patchControlPoints;        // hull shaders
	bool pixelVariants;            // takes GfxVkPixelVariant
	u32 depthSamplers;             // and these samplers may have a depth texture (GFXVK_BINDING_DEPTH)
	struct GfxVkWideShader *wide;  // GfxVkShader_KeepForWide's, or null
	VkPipelineLayout computeLayout;  // compute shaders: made with the shader
	VkPipeline computePipeline;
};

struct GfxVkBlendState
{
	u32 id;
	bool alphaToCoverage;
	VkPipelineColorBlendAttachmentState targets[GFXVK_MAX_COLOR_TARGETS];
};

struct GfxVkDepthStencilState
{
	u32 id;
	bool depthTest, depthWrite, stencilTest;
	VkCompareOp depthCompare;
	VkStencilOpState front, back;  // the reference is set per draw
};

struct GfxVkRasterizerState
{
	u32 id;
	VkPolygonMode polygonMode;
	VkCullModeFlags cullMode;
	bool frontCounterClockwise;
	bool depthClip;                // false: depth clamp
	float depthBias, depthBiasClamp, slopeScaledDepthBias;
};

struct GfxVkVertexLayout
{
	u32 id;
	u32 attributeCount;
	VkVertexInputAttributeDescription attributes[GFXVK_VERTEX_ATTRIBUTES];
	u32 streamCount;
	VkVertexInputRate streamRate[GFXVK_VERTEX_STREAMS];
};

GfxVkShader *GfxVkShader_Create(GfxVkStage stage, const u32 *spirv, u32 wordCount,
	const GfxVkShaderBinding *bindings, u32 bindingCount, u32 patchControlPoints);
void GfxVkShader_Destroy(GfxVkShader *shader);  // not while a queued frame uses it
// The state objects are made once from a description (id ignored) and live until shutdown, as the game's do.
const GfxVkBlendState *GfxVkBlendState_Create(const GfxVkBlendState *description);
const GfxVkDepthStencilState *GfxVkDepthStencilState_Create(const GfxVkDepthStencilState *description);
const GfxVkRasterizerState *GfxVkRasterizerState_Create(const GfxVkRasterizerState *description);
const GfxVkVertexLayout *GfxVkVertexLayout_Create(const GfxVkVertexLayout *description);

// Which of a target's two images a draw writes (gfx_wide.h).
static const VkFormat GFXVK_WIDE_FORMAT = VK_FORMAT_R16G16B16A16_SFLOAT;  // of the second one
enum GfxVkWideDraw : u32 { GFXVK_WIDE_NONE, GFXVK_WIDE_BOTH, GFXVK_WIDE_FIRST, GFXVK_WIDE_SECOND };

// What a pipeline is made for. The depth and stencil state, the culling and the depth bias aren't part of it: Vulkan 1.3
// sets them between draws, and without them the game's materials need a third as many pipelines.
struct GfxVkPipelineKey
{
	u32 shaders[GFXVK_GRAPHICS_STAGES];
	u32 vertexLayout, blend;
	u32 polygonMode, depthClip;
	u32 topologyClass;             // VkPrimitiveTopology of the class; the exact topology is set per draw
	u32 patchControlPoints;
	u32 colorCount;
	u32 colorFormats[GFXVK_MAX_COLOR_TARGETS];
	u32 depthFormat;
	u32 samples;
	u32 wideDraw;                  // GfxVkWideDraw; not NONE: colorFormats[1] is the target's second image's
	GfxVkPixelVariant pixelVariant;
};

// The objects the key's ids name. They must outlive the pipelines, or GfxVkPipelines_StopThreads must come first.
struct GfxVkPipelineParts
{
	const GfxVkShader *shaders[GFXVK_GRAPHICS_STAGES];
	const GfxVkVertexLayout *layout;
	const GfxVkBlendState *blend;
};

enum GfxVkPipelineState : u32
{
	GFXVK_PIPELINE_QUEUED,
	GFXVK_PIPELINE_BEING_MADE,
	GFXVK_PIPELINE_READY,
	GFXVK_PIPELINE_FAILED,
};

enum : u32 { GFXVK_DRAWN_SDR = 1, GFXVK_DRAWN_HDR = 2 };

struct GfxVkPipeline
{
	GfxVkPipelineKey key;
	VkPipeline pipeline;
	VkPipelineLayout layout;
	GfxVkPipelineParts parts;
	u32 state;                     // GfxVkPipelineState
	u32 drawn;                     // GFXVK_DRAWN_..., where a draw has used it
	// the rest is vk_pipeline.cpp's own
	u32 urgency, maker;
	GfxVkPipeline *next, *previous;
};

struct GfxVkStageBindings
{
	VkBuffer constantBuffer[GFXVK_CONSTANT_SLOTS];
	VkDeviceSize constantOffset[GFXVK_CONSTANT_SLOTS];
	VkDeviceSize constantRange[GFXVK_CONSTANT_SLOTS];
	VkSampler samplers[GFXVK_SAMPLER_SLOTS];
	GfxVkView resources[GFXVK_RESOURCE_SLOTS];
	GfxVkView unordered[GFXVK_UNORDERED_SLOTS];
	bool dirty;                    // the set no longer says what is bound: the next draw writes another
	bool unbound;                  // only it, or an offset into the constants, has to be bound again
	VkDescriptorSet set;           // the last one written, for the shader in force
};

class GfxDevice
{
public:
	// Recording. One device records one command buffer at a time (the render thread's, or a worker's own).
	void Begin(VkCommandBuffer commands);
	void End();
	// Goes on in another command buffer (GfxVk_Flush), or after other commands changed what this one has bound: everything
	// set stays set, and is given to Vulkan again. The render pass must have been ended.
	void Continue(VkCommandBuffer commands);
	// Ends the render pass, for commands Vulkan only takes outside one (copies, barriers); the next draw starts it again.
	void EndPass() { EndRendering(); }

	void SetRenderTargets(u32 colorCount, GfxVkImage *const *color, GfxVkImage *depth);
	// Draws convert colour to sRGB as it is stored, and back before they blend with it (D3DRS_SRGBWRITEENABLE), in the
	// targets that have an sRGB form (GfxVkImage::srgbTargetView). A change ends the render pass, so a draw that doesn't
	// blend had better have its shader convert (GfxVkPixelVariant::srgbWrite): GfxVkD3d9_SrgbThroughTarget.
	void SetSrgbWrite(bool enable);
	void ClearColor(GfxVkImage *image, const float *rgba);
	void ClearDepthStencil(GfxVkImage *image, bool clearDepth, float depth, bool clearStencil, u8 stencil);
	// Clears rectangles of the render targets in force: `aspects` picks all the colour targets, the depth, the stencil. The
	// colour is stored as it is given, whatever SetSrgbWrite says. Keeps the render pass, and counts for no occlusion query.
	bool ClearTargets(VkImageAspectFlags aspects, const float *rgba, float depth, u8 stencil, const VkRect2D *rects, u32 count);
	// A copy of a rectangle of level 0 to a rectangle of another image's: as it is, scaled (VK_FILTER_NEAREST or LINEAR), into
	// another format, or resolved from several samples (only as it is). False when the two don't allow it.
	bool CopyRect(GfxVkImage *from, const VkRect2D *fromRect, GfxVkImage *to, const VkRect2D *toRect, VkFilter filter);
	// A whole depth-stencil image of several samples to one of one sample: Vulkan has every GPU give the first sample's.
	bool ResolveDepthStencil(GfxVkImage *from, GfxVkImage *to);
	// From here to the matching close, the samples this device's draws pass are counted (GfxVkOcclusion_Samples).
	void OpenOcclusion(GfxVkOcclusion *query);
	void CloseOcclusion(GfxVkOcclusion *query);
	// Whether this device's draws count for the queries open (they are shared by all): the engine's do, copies' don't.
	void SetCountsSamples(bool enable) { countsSamples = enable; }
	void SetViewport(const int *rect, float minDepth, float maxDepth);
	// Where pixel centres are: at .5 (Vulkan's rule and Direct3D 10's, the default) or at whole coordinates (Direct3D
	// 9's), which moves everything drawn half a pixel right and down.
	void SetPixelCenters(bool whole);
	void SetScissor(const int *rect);
	void SetRenderStates(const GfxVkBlendState *blend, const GfxVkDepthStencilState *depthStencil,
		const GfxVkRasterizerState *rasterizer, u8 stencilRef);
	void SetPixelVariant(const GfxVkPixelVariant *variant);
	void SetShader(GfxVkStage stage, const GfxVkShader *shader);
	void SetVertexLayout(const GfxVkVertexLayout *layout);
	void SetTopology(VkPrimitiveTopology topology);
	void SetVertexBuffer(u32 stream, VkBuffer buffer, VkDeviceSize offset, u32 stride);
	void SetIndexBuffer(VkBuffer buffer, VkDeviceSize offset, VkIndexType type);

	void SetConstants(GfxVkStage stage, u32 slot, VkBuffer buffer, VkDeviceSize offset, VkDeviceSize range);
	// Copies constants into the frame's upload ring and binds them to a slot of every stage (the game's constant
	// buffers are shared by all stages: R_SetConstantBuffer, R_FlushConstantBuffers).
	bool UploadConstants(u32 slot, const void *data, u32 size);
	// The same for one stage: Direct3D 9's vertex and pixel shaders have constant registers of their own.
	bool UploadStageConstants(GfxVkStage stage, u32 slot, const void *data, u32 size);
	void SetSampler(GfxVkStage stage, u32 slot, VkSampler sampler);
	void SetTexture(GfxVkStage stage, u32 slot, GfxVkImage *image, VkImageView view);
	void SetBuffer(GfxVkStage stage, u32 slot, GfxVkBuffer *buffer, VkDeviceSize offset, VkDeviceSize range);
	void SetUnorderedTexture(GfxVkStage stage, u32 slot, GfxVkImage *image, VkImageView view);
	void SetUnorderedBuffer(GfxVkStage stage, u32 slot, GfxVkBuffer *buffer, VkDeviceSize offset,
		VkDeviceSize range);

	bool Draw(u32 vertexCount, u32 instanceCount, u32 firstVertex, u32 firstInstance);
	bool DrawIndexed(u32 indexCount, u32 instanceCount, u32 firstIndex, int vertexOffset, u32 firstInstance);
	bool Dispatch(u32 x, u32 y, u32 z);
	void CopyImageToBuffer(GfxVkImage *image, GfxVkBuffer *buffer);

	u32 drawCount, dispatchCount, pipelineBinds, descriptorSets, renderPasses;

private:
	bool BeginRendering();
	void EndRendering();
	bool PrepareImages(u32 firstStage, u32 stageCount);
	bool BindDescriptors(u32 firstStage, u32 stageCount, VkPipelineBindPoint bindPoint, VkPipelineLayout layout);
	bool FlushDraw();
	void FlushStates();
	void EndSegment();
	GfxVkImage *Wide() const;
	bool StartWide();
	bool SecondWide(bool counted);
	bool WideReads(bool *linear) const;

	VkCommandBuffer cmd;
	bool rendering;
	VkExtent2D area;               // of the render pass in progress
	bool countsSamples, segment;   // segment: a stretch of drawing is being counted (GfxVkOcclusion)
	u32 colorCount;
	GfxVkImage *color[GFXVK_MAX_COLOR_TARGETS];
	GfxVkImage *depth;

	const GfxVkShader *shaders[GFXVK_STAGES];
	const GfxVkVertexLayout *vertexLayout;
	const GfxVkBlendState *blend;
	const GfxVkDepthStencilState *depthStencil;
	const GfxVkRasterizerState *rasterizer;
	GfxVkPixelVariant pixelVariant;
	u32 depthTextures;             // the pixel shader's s0-s15 that have a depth format bound
	bool wholePixelCenters;
	bool srgbWrite;
	u32 wideDraw;                  // GfxVkWideDraw of the next draw
	VkPrimitiveTopology topology;
	const GfxVkPipeline *pipeline;
	VkPipeline boundPipeline;
	VkPipelineLayout boundLayout;

	VkViewport viewport;
	VkRect2D scissor;
	u32 stencilRef;
	VkBuffer vertexBuffer[GFXVK_VERTEX_STREAMS];
	VkDeviceSize vertexOffset[GFXVK_VERTEX_STREAMS];
	VkDeviceSize vertexStride[GFXVK_VERTEX_STREAMS];
	VkBuffer indexBuffer;
	VkDeviceSize indexOffset;
	VkIndexType indexType;

	GfxVkStageBindings bindings[GFXVK_STAGES];
	// what was given of the states that aren't in the pipeline, and whether any of it has to be given again
	GfxVkDepthStencilState givenDepth;
	GfxVkRasterizerState givenRaster;
	bool statesDirty, statesUnknown;
	bool pipelineDirty, viewportDirty, scissorDirty, stencilDirty, topologyDirty, vertexDirty, indexDirty;
	bool imagesDirty;
};

// ---- pipelines (vk_pipeline.cpp) ---------------------------------------------------------------------------------
// Making one takes a driver milliseconds, sometimes a tenth of a second. So those that will be drawn with are made ahead, on
// threads of their own (engine/vk_pipelines.h knows which); a draw only looks its pipeline up, without a lock.

// A key with what doesn't tell two pipelines apart taken out of it (states this pixel shader ignores, features the GPU
// lacks), so that every way to the same pipeline finds the same one. The ids are filled in from `parts`. SetTargets comes
// first; wideDraw is a GfxVkWideDraw, not NONE only with one colour target that has or will have a second image.
void GfxVkPipeline_SetTargets(GfxVkPipelineKey *key, u32 colorCount, GfxVkImage *const *color, const GfxVkImage *depth,
	bool srgbWrite, u32 wideDraw);
void GfxVkPipeline_FinishKey(GfxVkPipelineKey *key, const GfxVkPipelineParts *parts, const GfxVkPixelVariant *variant);

// For a draw: the pipeline, ready. One that nobody asked for before is made here and now; one still queued is taken from
// the queue and made here; one being made is waited for, alone, and its thread hurried. Null: it can't be made.
const GfxVkPipeline *GfxVkPipeline_Get(const GfxVkPipelineKey *key, const GfxVkPipelineParts *parts);
// Asks for one ahead of time, from any thread; lower urgencies (0 to GFXVK_URGENCIES - 1) are made first. One already asked
// for only moves forward. False: the table is full.
enum { GFXVK_URGENCIES = 3 };
bool GfxVkPipeline_Queue(const GfxVkPipelineKey *key, const GfxVkPipelineParts *parts, u32 urgency);

// The threads, at a priority below everything of the game's. `idle` is called on the first of them, between two pipelines
// and twice a second while nothing is queued. cacheData: what GfxVkPipelines_CacheData gave an earlier
// run on this GPU and driver, or null; the caller has checked that it is.
void GfxVkPipelines_Start(u32 threads, const void *cacheData, u64 cacheSize, void (*idle)());
// While a map loads all the threads work, in a match only the first goes on; with nothing else to do but wait for them, they
// all run at the priority of the game's.
enum GfxVkPipelinePace : u32 { GFXVK_PACE_LOADING, GFXVK_PACE_PLAYING, GFXVK_PACE_AWAITED };
void GfxVkPipelines_SetPace(GfxVkPipelinePace pace);
void GfxVkPipelines_StopThreads();  // finishes only what they are making; draws go on making their own
void GfxVkPipelines_Shutdown();     // the GPU must be done with them
u32 GfxVkPipelines_Count();
// How many of the first `urgencies` urgencies are still to be made.
u32 GfxVkPipelines_Pending(u32 urgencies);
// The driver's cache, to be freed with GfxVkPlatform_Free. Null: there is none.
void *GfxVkPipelines_CacheData(u64 *size);
// Every pipeline there is, in no order; `visit` may read all but `state`'s own.
void GfxVkPipelines_Visit(void (*visit)(const GfxVkPipeline *pipeline, void *data), void *data);

struct GfxVkPipelineStats
{
	u32 ahead;                     // made by the threads
	u32 byDraws;                   // made by a draw, nobody having asked for them
	u32 taken;                     // a draw needed one that was still queued, and made it
	u32 waited;                    // or one that was being made, and waited
	u32 drawn;                     // different ones drawn with
	double aheadMs, drawMs, longestDrawMs;  // spent on the threads; by draws, making or waiting
};
extern GfxVkPipelineStats gfxVkPipelineStats;  // the draws' own are the render thread's
