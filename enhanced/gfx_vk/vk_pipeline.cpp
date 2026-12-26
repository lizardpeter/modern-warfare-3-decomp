// Shaders, state objects and the pipeline cache (gfx_device.h).
//
// Direct3D takes a draw's state piece by piece (Direct3D 9 as render states, one at a time); Vulkan wants one pipeline that
// already contains the shaders, the vertex layout and the blend state, built for the target formats in use. The game keeps few
// distinct states (its state objects are made once from material state bits and shared), so pipelines are found by the
// identities of the objects in force.
//
// A pipeline is made by whoever takes it out of the queue: a thread of the renderer's own, ahead of the draws, or the draw
// that needs it first. One lock guards the queue and every change of a pipeline's state, and is never held while one is
// made. Finding one takes no lock: entries are only ever added, each published whole.

#include <string.h>

#include "../include/enhanced/cpu.h"
#include "gfx_device.h"
#include "sm3_spirv.h"
#include "vk_platform.h"

enum
{
	PIPELINE_TABLE = 65536,  // slots, a power of two; filled to at most half (shaders, and so these, live on from map to map)
};

static GfxVkPipeline *s_pipelines[PIPELINE_TABLE];
static u32 s_pipelineCount;
static u32 s_nextId;

static u32 NextId()
{
	return __atomic_add_fetch(&s_nextId, 1, __ATOMIC_RELAXED);
}

static VkShaderStageFlagBits StageBit(GfxVkStage stage)
{
	switch (stage)
	{
	case GFXVK_VS:
		return VK_SHADER_STAGE_VERTEX_BIT;
	case GFXVK_PS:
		return VK_SHADER_STAGE_FRAGMENT_BIT;
	case GFXVK_GS:
		return VK_SHADER_STAGE_GEOMETRY_BIT;
	case GFXVK_HS:
		return VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT;
	case GFXVK_DS:
		return VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT;
	default:
		return VK_SHADER_STAGE_COMPUTE_BIT;
	}
}

GfxVkShader *GfxVkShader_Create(GfxVkStage stage, const u32 *spirv, u32 wordCount,
	const GfxVkShaderBinding *bindings, u32 bindingCount, u32 patchControlPoints)
{
	if (bindingCount > GFXVK_BINDINGS)
	{
		GfxVk_SetError("a shader with too many bindings", 0);
		return nullptr;
	}
	GfxVkShader *shader = (GfxVkShader *)GfxVkPlatform_Alloc(sizeof(GfxVkShader));
	if (!shader)
		return nullptr;
	shader->id = NextId();
	shader->stage = stage;
	shader->patchControlPoints = patchControlPoints;
	shader->bindingCount = bindingCount;
	shader->index.Build(bindings, bindingCount);
	VkDescriptorSetLayoutBinding layoutBindings[GFXVK_BINDINGS];
	for (u32 i = 0; i < bindingCount; i++)
	{
		shader->bindings[i] = bindings[i];
		layoutBindings[i].binding = bindings[i].binding;
		layoutBindings[i].descriptorType = bindings[i].type;
		layoutBindings[i].descriptorCount = 1;
		layoutBindings[i].stageFlags = StageBit(stage);
		layoutBindings[i].pImmutableSamplers = nullptr;
	}
	VkShaderModuleCreateInfo module = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
	module.codeSize = (size_t)wordCount * 4;
	module.pCode = spirv;
	VkResult result = vk.CreateShaderModule(gfxVk.device, &module, nullptr, &shader->module);
	if (result == VK_SUCCESS)
	{
		VkDescriptorSetLayoutCreateInfo layout = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
		layout.bindingCount = bindingCount;
		layout.pBindings = layoutBindings;
		result = vk.CreateDescriptorSetLayout(gfxVk.device, &layout, nullptr, &shader->setLayout);
	}
	if (result == VK_SUCCESS && stage == GFXVK_CS)
	{
		VkPipelineLayoutCreateInfo layout = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
		layout.setLayoutCount = 1;
		layout.pSetLayouts = &shader->setLayout;
		result = vk.CreatePipelineLayout(gfxVk.device, &layout, nullptr, &shader->computeLayout);
		if (result == VK_SUCCESS)
		{
			VkComputePipelineCreateInfo info = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
			info.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
			info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
			info.stage.module = shader->module;
			info.stage.pName = "main";
			info.layout = shader->computeLayout;
			result = vk.CreateComputePipelines(gfxVk.device, VK_NULL_HANDLE, 1, &info, nullptr,
				&shader->computePipeline);
		}
	}
	if (result != VK_SUCCESS)
	{
		GfxVk_SetError("creating a shader", result);
		return nullptr;  // start-up fails on this; what was made goes with the device
	}
	return shader;
}

GfxVkShader *GfxVkShader_CreateSm3(const GfxVkSm3Shader *sm3)
{
	// The float registers change with nearly every draw, and what else is bound doesn't: bound at an offset given with the
	// set (a dynamic uniform buffer), new values need no new descriptor set.
	GfxVkShaderBinding bindings[sizeof(sm3->bindings) / sizeof(sm3->bindings[0])];
	for (u32 i = 0; i < sm3->bindingCount; i++)
	{
		bindings[i] = sm3->bindings[i];
		if (bindings[i].binding == 0)
			bindings[i].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
	}
	GfxVkShader *shader = GfxVkShader_Create(sm3->stage, sm3->spirv, sm3->wordCount, bindings, sm3->bindingCount, 0);
	if (!shader)
		return nullptr;
	shader->pixelVariants = sm3->stage == GFXVK_PS;
	shader->depthSamplers = sm3->depthSamplers;
	return shader;
}

struct GfxVkWideShader
{
	VkShaderModule module;  // null until a pipeline asks; any of the pipeline threads makes it
	GfxVkSm3Options options;
	u32 tokenCount;
	u32 tokens[1];
};

bool GfxVkShader_KeepForWide(GfxVkShader *shader, const u32 *tokens, u32 tokenCount, const GfxVkSm3Options *options)
{
	GfxVkWideShader *wide = (GfxVkWideShader *)GfxVkPlatform_Alloc(sizeof(GfxVkWideShader) + (size_t)tokenCount * 4);
	if (!wide)
		return false;
	wide->module = VK_NULL_HANDLE;
	wide->options = *options;
	wide->options.wideOutput = true;
	wide->tokenCount = tokenCount;
	memcpy(wide->tokens, tokens, (size_t)tokenCount * 4);
	shader->wide = wide;
	return true;
}

// The module that writes the second image too. Null: it couldn't be made.
static VkShaderModule WideModule(GfxVkWideShader *wide)
{
	VkShaderModule made = __atomic_load_n(&wide->module, __ATOMIC_ACQUIRE);
	if (made)
		return made;
	GfxVkSm3Shader converted;
	if (GfxVkSm3_Convert(wide->tokens, wide->tokenCount, &wide->options, &converted))
	{
		VkShaderModuleCreateInfo info = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
		info.codeSize = (size_t)converted.wordCount * 4;
		info.pCode = converted.spirv;
		if (vk.CreateShaderModule(gfxVk.device, &info, nullptr, &made) != VK_SUCCESS)
			made = VK_NULL_HANDLE;
	}
	GfxVkSm3_Free(&converted);
	VkShaderModule other = VK_NULL_HANDLE;
	if (made && !__atomic_compare_exchange_n(&wide->module, &other, made, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
	{
		// another thread was first
		vk.DestroyShaderModule(gfxVk.device, made, nullptr);
		made = other;
	}
	return made;
}

void GfxVkShader_Destroy(GfxVkShader *shader)
{
	if (shader->wide)
	{
		if (shader->wide->module)
			vk.DestroyShaderModule(gfxVk.device, shader->wide->module, nullptr);
		GfxVkPlatform_Free(shader->wide);
	}
	if (shader->computePipeline)
		vk.DestroyPipeline(gfxVk.device, shader->computePipeline, nullptr);
	if (shader->computeLayout)
		vk.DestroyPipelineLayout(gfxVk.device, shader->computeLayout, nullptr);
	vk.DestroyDescriptorSetLayout(gfxVk.device, shader->setLayout, nullptr);
	vk.DestroyShaderModule(gfxVk.device, shader->module, nullptr);
	GfxVkPlatform_Free(shader);
}

template <typename T>
static const T *CreateState(const T *description)
{
	T *state = (T *)GfxVkPlatform_Alloc(sizeof(T));
	if (!state)
		return nullptr;
	memcpy(state, description, sizeof(T));  // padding too: d3d9_state.cpp compares them as bytes
	state->id = NextId();
	return state;
}

const GfxVkBlendState *GfxVkBlendState_Create(const GfxVkBlendState *description)
{
	return CreateState(description);
}

const GfxVkDepthStencilState *GfxVkDepthStencilState_Create(const GfxVkDepthStencilState *description)
{
	return CreateState(description);
}

const GfxVkRasterizerState *GfxVkRasterizerState_Create(const GfxVkRasterizerState *description)
{
	return CreateState(description);
}

const GfxVkVertexLayout *GfxVkVertexLayout_Create(const GfxVkVertexLayout *description)
{
	return CreateState(description);
}

static bool HasStencil(VkFormat format)
{
	return format == VK_FORMAT_D24_UNORM_S8_UINT || format == VK_FORMAT_D32_SFLOAT_S8_UINT
		|| format == VK_FORMAT_D16_UNORM_S8_UINT;
}

static VkPipelineCache s_cache;

static VkResult BuildPipeline(GfxVkPipeline *entry)
{
	const GfxVkPipelineKey *key = &entry->key;
	const GfxVkShader *const *shaders = entry->parts.shaders;
	const GfxVkVertexLayout *layout = entry->parts.layout;
	const GfxVkBlendState *blend = entry->parts.blend;
	VkDescriptorSetLayout sets[GFXVK_GRAPHICS_STAGES];
	VkPipelineShaderStageCreateInfo stages[GFXVK_GRAPHICS_STAGES];
	u32 stageCount = 0;
	// Direct3D 9's fixed pixel steps (GfxVkPixelVariant), by the constant ids sm3_spirv.h gives them
	static_assert(sizeof(GfxVkPixelVariant) == GFXVK_SM3_SPEC_COUNT * 4, "one constant per member, in order");
	VkSpecializationMapEntry constants[GFXVK_SM3_SPEC_COUNT];
	for (u32 i = 0; i < GFXVK_SM3_SPEC_COUNT; i++)
		constants[i] = {i, i * 4, 4};
	const VkSpecializationInfo variant = {GFXVK_SM3_SPEC_COUNT, constants, sizeof(key->pixelVariant),
		&key->pixelVariant};
	for (u32 i = 0; i < GFXVK_GRAPHICS_STAGES; i++)
	{
		sets[i] = shaders[i] ? shaders[i]->setLayout : gfxVk.emptySetLayout;
		if (!shaders[i])
			continue;
		VkPipelineShaderStageCreateInfo *stage = &stages[stageCount++];
		memset(stage, 0, sizeof(*stage));
		stage->sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
		stage->stage = StageBit((GfxVkStage)i);
		stage->module = key->wideDraw && shaders[i]->wide ? WideModule(shaders[i]->wide) : shaders[i]->module;
		if (!stage->module)
			return VK_ERROR_OUT_OF_HOST_MEMORY;
		stage->pName = "main";
		stage->pSpecializationInfo = shaders[i]->pixelVariants ? &variant : nullptr;
	}
	VkPipelineLayoutCreateInfo layoutInfo = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
	layoutInfo.setLayoutCount = GFXVK_GRAPHICS_STAGES;
	layoutInfo.pSetLayouts = sets;
	VkResult result = vk.CreatePipelineLayout(gfxVk.device, &layoutInfo, nullptr, &entry->layout);
	if (result != VK_SUCCESS)
		return result;

	VkVertexInputBindingDescription streams[GFXVK_VERTEX_STREAMS];
	u32 streamCount = 0;
	if (layout)
	{
		for (u32 i = 0; i < layout->streamCount; i++)
		{
			streams[streamCount].binding = i;
			streams[streamCount].stride = 0;  // set with the buffers, per draw
			streams[streamCount].inputRate = layout->streamRate[i];
			streamCount++;
		}
	}
	VkPipelineVertexInputStateCreateInfo vertexInput = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
	vertexInput.vertexBindingDescriptionCount = streamCount;
	vertexInput.pVertexBindingDescriptions = streams;
	vertexInput.vertexAttributeDescriptionCount = layout ? layout->attributeCount : 0;
	vertexInput.pVertexAttributeDescriptions = layout ? layout->attributes : nullptr;

	VkPipelineInputAssemblyStateCreateInfo assembly = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
	assembly.topology = (VkPrimitiveTopology)key->topologyClass;

	VkPipelineTessellationStateCreateInfo tessellation = {VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO};
	tessellation.patchControlPoints = key->patchControlPoints;

	VkPipelineViewportStateCreateInfo viewport = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
	viewport.viewportCount = 1;
	viewport.scissorCount = 1;

	VkPipelineRasterizationStateCreateInfo raster = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
	raster.depthClampEnable = !key->depthClip;
	raster.polygonMode = (VkPolygonMode)key->polygonMode;
	raster.lineWidth = 1.0f;

	VkPipelineMultisampleStateCreateInfo multisample = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
	multisample.rasterizationSamples = (VkSampleCountFlagBits)key->samples;
	multisample.alphaToCoverageEnable = blend->alphaToCoverage;

	VkPipelineDepthStencilStateCreateInfo depth = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};

	VkPipelineColorBlendAttachmentState targets[GFXVK_MAX_COLOR_TARGETS];
	for (u32 i = 0; i < key->colorCount; i++)
		targets[i] = blend->targets[gfxVk.enabled.independentBlend && !key->wideDraw ? i : 0];
	if (key->wideDraw == GFXVK_WIDE_FIRST)
		targets[1].colorWriteMask = 0;
	else if (key->wideDraw == GFXVK_WIDE_SECOND)
		targets[0].colorWriteMask = 0;
	VkPipelineColorBlendStateCreateInfo colorBlend = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
	colorBlend.attachmentCount = key->colorCount;
	colorBlend.pAttachments = targets;

	const VkDynamicState dynamicStates[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR,
		VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY,
		VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE, VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_FRONT_FACE,
		VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE, VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,
		VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP, VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE,
		VK_DYNAMIC_STATE_STENCIL_OP, VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK};
	VkPipelineDynamicStateCreateInfo dynamic = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
	dynamic.dynamicStateCount = sizeof(dynamicStates) / sizeof(dynamicStates[0]);
	dynamic.pDynamicStates = dynamicStates;

	VkFormat colorFormats[GFXVK_MAX_COLOR_TARGETS];
	for (u32 i = 0; i < key->colorCount; i++)
		colorFormats[i] = (VkFormat)key->colorFormats[i];
	VkPipelineRenderingCreateInfo rendering = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
	rendering.colorAttachmentCount = key->colorCount;
	rendering.pColorAttachmentFormats = colorFormats;
	rendering.depthAttachmentFormat = (VkFormat)key->depthFormat;
	rendering.stencilAttachmentFormat = HasStencil((VkFormat)key->depthFormat) ? (VkFormat)key->depthFormat
		: VK_FORMAT_UNDEFINED;

	VkGraphicsPipelineCreateInfo info = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
	info.pNext = &rendering;
	info.stageCount = stageCount;
	info.pStages = stages;
	info.pVertexInputState = &vertexInput;
	info.pInputAssemblyState = &assembly;
	info.pTessellationState = key->patchControlPoints ? &tessellation : nullptr;
	info.pViewportState = &viewport;
	info.pRasterizationState = &raster;
	info.pMultisampleState = &multisample;
	info.pDepthStencilState = &depth;
	info.pColorBlendState = &colorBlend;
	info.pDynamicState = &dynamic;
	info.layout = entry->layout;
	result = vk.CreateGraphicsPipelines(gfxVk.device, s_cache, 1, &info, nullptr, &entry->pipeline);
	if (result != VK_SUCCESS)
	{
		vk.DestroyPipelineLayout(gfxVk.device, entry->layout, nullptr);
		entry->pipeline = VK_NULL_HANDLE;
		entry->layout = VK_NULL_HANDLE;
	}
	return result;
}

void GfxVkPipeline_SetTargets(GfxVkPipelineKey *key, u32 colorCount, GfxVkImage *const *color, const GfxVkImage *depth,
	bool srgbWrite, u32 wideDraw)
{
	key->colorCount = colorCount;
	for (u32 i = 0; i < colorCount; i++)
		key->colorFormats[i] = srgbWrite && color[i]->srgbTargetView ? color[i]->srgbTargetFormat : color[i]->format;
	key->wideDraw = wideDraw;
	key->pixelVariant.wide = !wideDraw ? 0 : srgbWrite ? 2 : 1;
	if (wideDraw)
	{
		key->colorCount = 2;
		key->colorFormats[1] = GFXVK_WIDE_FORMAT;
	}
	key->depthFormat = depth ? depth->format : VK_FORMAT_UNDEFINED;
	key->samples = colorCount ? color[0]->samples : depth ? depth->samples : VK_SAMPLE_COUNT_1_BIT;
}

void GfxVkPipeline_FinishKey(GfxVkPipelineKey *key, const GfxVkPipelineParts *parts, const GfxVkPixelVariant *variant)
{
	for (u32 i = 0; i < GFXVK_GRAPHICS_STAGES; i++)
		key->shaders[i] = parts->shaders[i] ? parts->shaders[i]->id : 0;
	key->vertexLayout = parts->layout ? parts->layout->id : 0;
	key->blend = parts->blend->id;
	if (!gfxVk.enabled.fillModeNonSolid)
		key->polygonMode = VK_POLYGON_MODE_FILL;
	key->depthClip = key->depthClip || !gfxVk.enabled.depthClamp;
	key->patchControlPoints = parts->shaders[GFXVK_HS] ? parts->shaders[GFXVK_HS]->patchControlPoints : 0;
	// only what this pixel shader can tell apart: states it ignores must not build another pipeline
	const GfxVkShader *ps = parts->shaders[GFXVK_PS];
	const u32 wide = key->pixelVariant.wide;
	__builtin_memset(&key->pixelVariant, 0, sizeof(key->pixelVariant));
	if (key->wideDraw && !(ps && ps->pixelVariants))
		key->wideDraw = GFXVK_WIDE_FIRST;  // a pixel shader that isn't Direct3D's has nothing to say to the second image
	if (ps && ps->pixelVariants)
	{
		key->pixelVariant = *variant;
		key->pixelVariant.wide = wide && variant->srgbWrite ? 2 : wide;
		key->pixelVariant.depthTextures &= ps->depthSamplers;
	}
	if (!ps || !ps->pixelVariants || variant->alphaFunc == VK_COMPARE_OP_ALWAYS)
	{
		key->pixelVariant.alphaFunc = VK_COMPARE_OP_ALWAYS;
		key->pixelVariant.alphaRef = 0;
		key->pixelVariant.alphaMax = 255;
	}
}

// ---- the queue ---------------------------------------------------------------------------------------------
enum { MAX_THREADS = 16, NOBODY = MAX_THREADS };

static struct
{
	GfxVkPipeline *first, *last;
} s_queues[GFXVK_URGENCIES];
static u32 s_pending[GFXVK_URGENCIES];  // queued or being made ahead
static volatile char s_lock;
static GfxVkThread s_threads[MAX_THREADS];
static u32 s_threadCount;
static u32 s_stopping;
static GfxVkPipelinePace s_pace;
static GfxVkSemaphore s_work;           // counts at least what is queued
static GfxVkSemaphore s_made;           // posted for a draw that waits
static u32 s_waiters;
static void (*s_idle)();
GfxVkPipelineStats gfxVkPipelineStats;

// Held for a few instructions at a time.
static void Lock()
{
	while (__atomic_test_and_set(&s_lock, __ATOMIC_ACQUIRE))
		__builtin_ia32_pause();
}

static void Unlock()
{
	__atomic_clear(&s_lock, __ATOMIC_RELEASE);
}

static void Append(GfxVkPipeline *entry, u32 urgency)
{
	entry->urgency = urgency;
	entry->next = nullptr;
	entry->previous = s_queues[urgency].last;
	(entry->previous ? entry->previous->next : s_queues[urgency].first) = entry;
	s_queues[urgency].last = entry;
}

static void Unlink(GfxVkPipeline *entry)
{
	(entry->previous ? entry->previous->next : s_queues[entry->urgency].first) = entry->next;
	(entry->next ? entry->next->previous : s_queues[entry->urgency].last) = entry->previous;
	entry->next = entry->previous = nullptr;
}

// Makes an entry this thread has put into GFXVK_PIPELINE_BEING_MADE. False: it can't be made.
static bool Make(GfxVkPipeline *entry, bool wasQueued)
{
	const VkResult result = BuildPipeline(entry);
	if (result != VK_SUCCESS && entry->maker == NOBODY)
		GfxVk_SetError("vkCreateGraphicsPipelines", result);
	Lock();
	__atomic_store_n(&entry->state, result == VK_SUCCESS ? GFXVK_PIPELINE_READY : GFXVK_PIPELINE_FAILED, __ATOMIC_RELEASE);
	if (wasQueued)
		__atomic_sub_fetch(&s_pending[entry->urgency], 1, __ATOMIC_RELAXED);
	const u32 waiters = s_waiters;
	Unlock();
	if (waiters)
		GfxVkPlatform_Post(&s_made, waiters);
	return result == VK_SUCCESS;
}

// Only the in-memory probe order depends on this mix. Keep the four loads live
// for the exact comparison, including when probing past a bucket collision.
struct PipelineWords
{
	__m256i a, b, c, d;

	__attribute__((target("avx2"))) explicit PipelineWords(const GfxVkPipelineKey *key)
	{
		static_assert(sizeof(*key) == 116, "update the pipeline word groups");
		const unsigned char *p = (const unsigned char *)key;
		a = _mm256_loadu_si256((const __m256i *)(p + 0));
		b = _mm256_loadu_si256((const __m256i *)(p + 32));
		c = _mm256_loadu_si256((const __m256i *)(p + 64));
		d = _mm256_loadu_si256((const __m256i *)(p + 84));  // last 32 bytes, overlaps c
	}

	__attribute__((target("avx2"))) u32 Bucket() const
	{
		// Give each word a distinct odd multiplier. Ignore the three repeated
		// words in d. Fold high bits down before reducing the eight lanes.
		const __m256i x = _mm256_mullo_epi32(a, _mm256_setr_epi32(
			0x9e3779b1, 0x85ebca77, 0xc2b2ae3d, 0x27d4eb2f, 0x165667b1, 0xd3a2646d, 0xfd7046c5, 0xb55a4f09));
		const __m256i y = _mm256_mullo_epi32(b, _mm256_setr_epi32(
			0x94d049bb, 0x369dea0f, 0x7feb352d, 0x846ca68b, 0x21f0aaad, 0x735a2d97, 0x2c1b3c6d, 0x297a2d39));
		const __m256i z = _mm256_mullo_epi32(c, _mm256_setr_epi32(
			0x632be5ab, 0x85157af5, 0x58f38ded, 0x91e10da5, 0xd1b54a35, 0xdb4f0b91, 0xbbe05633, 0xa0f2ec75));
		const __m256i w = _mm256_mullo_epi32(d, _mm256_setr_epi32(
			0, 0, 0, 0x89e18285, 0xc6bc2797, 0xca01f9dd, 0x4973f715, 0x6eed0e9d));
		const __m256i sum = _mm256_add_epi32(_mm256_add_epi32(x, y), _mm256_add_epi32(z, w));
		const __m256i lanes = _mm256_xor_si256(sum, _mm256_srli_epi32(sum, 16));
		__m128i s = _mm_add_epi32(_mm256_castsi256_si128(lanes), _mm256_extracti128_si256(lanes, 1));
		s = _mm_add_epi32(s, _mm_srli_si128(s, 8));
		s = _mm_add_epi32(s, _mm_srli_si128(s, 4));
		u32 h = (u32)_mm_cvtsi128_si32(s);
		h *= 0x85ebca77u;
		return (h ^ (h >> 16)) & (PIPELINE_TABLE - 1);
	}

	__attribute__((target("avx2"))) bool Matches(const GfxVkPipelineKey *key) const
	{
		const PipelineWords other(key);
		const __m256i ab = _mm256_or_si256(_mm256_xor_si256(a, other.a), _mm256_xor_si256(b, other.b));
		const __m256i cd = _mm256_or_si256(_mm256_xor_si256(c, other.c), _mm256_xor_si256(d, other.d));
		const __m256i diff = _mm256_or_si256(ab, cd);
		return _mm256_testz_si256(diff, diff);
	}
};

__attribute__((target("avx2"))) static GfxVkPipeline *Find(const GfxVkPipelineKey *key, u32 *slot)
{
	const u32 mask = PIPELINE_TABLE - 1;
	const PipelineWords words(key);
	for (*slot = words.Bucket();; *slot = (*slot + 1) & mask)
	{
		GfxVkPipeline *entry = __atomic_load_n(&s_pipelines[*slot], __ATOMIC_ACQUIRE);
		if (!entry || words.Matches(&entry->key))
			return entry;
	}
}

// The key's entry, new when there was none: then in the queue, or with urgency GFXVK_URGENCIES the caller's to make.
static GfxVkPipeline *Add(const GfxVkPipelineKey *key, const GfxVkPipelineParts *parts, u32 urgency, bool *added)
{
	*added = false;
	GfxVkPipeline *made = (GfxVkPipeline *)GfxVkPlatform_Alloc(sizeof(GfxVkPipeline));
	if (!made)
	{
		GfxVk_SetError("out of memory for a pipeline", 0);
		return nullptr;
	}
	made->key = *key;
	made->parts = *parts;
	made->maker = NOBODY;
	Lock();
	u32 slot;
	GfxVkPipeline *entry = Find(key, &slot);  // another thread may have added it meanwhile
	const bool full = s_pipelineCount >= PIPELINE_TABLE / 2;
	if (!entry && !full)
	{
		entry = made;
		*added = true;
		if (urgency < GFXVK_URGENCIES)
		{
			Append(entry, urgency);
			__atomic_add_fetch(&s_pending[urgency], 1, __ATOMIC_RELAXED);
		}
		else
			entry->state = GFXVK_PIPELINE_BEING_MADE;
		__atomic_store_n(&s_pipelines[slot], entry, __ATOMIC_RELEASE);
		s_pipelineCount++;
	}
	Unlock();
	if (entry != made)
		GfxVkPlatform_Free(made);
	if (!entry)
		GfxVk_SetError("the pipeline table is full", 0);
	return entry;
}

bool GfxVkPipeline_Queue(const GfxVkPipelineKey *key, const GfxVkPipelineParts *parts, u32 urgency)
{
	u32 slot;
	bool added = false;
	GfxVkPipeline *entry = Find(key, &slot);
	if (!entry && !(entry = Add(key, parts, urgency, &added)))
		return false;
	if (added)
	{
		GfxVkPlatform_Post(&s_work, s_threadCount ? 1 : 0);
		return true;
	}
	if (__atomic_load_n(&entry->state, __ATOMIC_ACQUIRE) != GFXVK_PIPELINE_QUEUED)
		return true;
	Lock();
	if (entry->state == GFXVK_PIPELINE_QUEUED && urgency < entry->urgency)
	{
		Unlink(entry);
		s_pending[entry->urgency]--;
		Append(entry, urgency);
		s_pending[urgency]++;
	}
	Unlock();
	return true;
}

// A draw's pipeline that isn't ready: `added` when this draw is the first to ask for it.
static bool Finish(GfxVkPipeline *entry, bool added)
{
	GfxVkPipelineStats *stats = &gfxVkPipelineStats;
	const double start = GfxVkPlatform_Milliseconds();
	bool mine = added;
	if (added)
		stats->byDraws++;
	else
	{
		Lock();
		if (entry->state == GFXVK_PIPELINE_QUEUED)
		{
			Unlink(entry);
			entry->state = GFXVK_PIPELINE_BEING_MADE;
			mine = true;
			stats->taken++;
		}
		else if (entry->state == GFXVK_PIPELINE_BEING_MADE)
			stats->waited++;
		s_waiters += !mine;
		Unlock();
	}
	if (mine)
		Make(entry, !added);
	else
	{
		const u32 maker = entry->maker;
		bool hurried = false;
		while (__atomic_load_n(&entry->state, __ATOMIC_ACQUIRE) == GFXVK_PIPELINE_BEING_MADE)
		{
			if (!hurried && maker < s_threadCount)
				GfxVkPlatform_HurryThread(&s_threads[maker], hurried = true);
			GfxVkPlatform_Wait(&s_made, 1000);
		}
		if (hurried)
			GfxVkPlatform_HurryThread(&s_threads[maker], false);
		Lock();
		s_waiters--;
		Unlock();
	}
	const double took = GfxVkPlatform_Milliseconds() - start;
	stats->drawMs += took;
	if (took > stats->longestDrawMs)
		stats->longestDrawMs = took;
	if (entry->state == GFXVK_PIPELINE_READY)
		return true;
	if (!mine)
		GfxVk_SetError("a pipeline that couldn't be made", 0);
	return false;
}

const GfxVkPipeline *GfxVkPipeline_Get(const GfxVkPipelineKey *key, const GfxVkPipelineParts *parts)
{
	u32 slot;
	bool added = false;
	GfxVkPipeline *entry = Find(key, &slot);
	if (!entry && !(entry = Add(key, parts, GFXVK_URGENCIES, &added)))
		return nullptr;
	if (__atomic_load_n(&entry->state, __ATOMIC_ACQUIRE) != GFXVK_PIPELINE_READY && !Finish(entry, added))
		return nullptr;
	const u32 mode = gfxVk.wideTargets ? GFXVK_DRAWN_HDR : GFXVK_DRAWN_SDR;
	if (!(entry->drawn & mode))
	{
		__atomic_or_fetch(&entry->drawn, mode, __ATOMIC_RELEASE);
		__atomic_add_fetch(&gfxVkPipelineStats.drawn, 1, __ATOMIC_RELEASE);
	}
	return entry;
}

// ---- the threads ---------------------------------------------------------------------------------------------
static void RunThread(void *argument)
{
	const u32 self = (u32)(size_t)argument;
	while (!__atomic_load_n(&s_stopping, __ATOMIC_ACQUIRE))
	{
		GfxVkPipeline *entry = nullptr;
		Lock();
		for (u32 i = 0; i < GFXVK_URGENCIES && !entry && (!self || s_pace != GFXVK_PACE_PLAYING); i++)
			entry = s_queues[i].first;
		if (entry)
		{
			Unlink(entry);
			entry->maker = self;
			entry->state = GFXVK_PIPELINE_BEING_MADE;
		}
		Unlock();
		if (entry)
		{
			const double start = GfxVkPlatform_Milliseconds();
			Make(entry, true);
			const double took = GfxVkPlatform_Milliseconds() - start;
			Lock();
			gfxVkPipelineStats.ahead++;
			gfxVkPipelineStats.aheadMs += took;
			Unlock();
		}
		if ((entry || !GfxVkPlatform_Wait(&s_work, 500)) && !self && s_idle)
			s_idle();
	}
}

void GfxVkPipelines_Start(u32 threads, const void *cacheData, u64 cacheSize, void (*idle)())
{
	VkPipelineCacheCreateInfo info = {VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
	info.initialDataSize = cacheSize;
	info.pInitialData = cacheData;
	if (vk.CreatePipelineCache(gfxVk.device, &info, nullptr, &s_cache) != VK_SUCCESS)
	{
		info.initialDataSize = 0;
		info.pInitialData = nullptr;
		if (vk.CreatePipelineCache(gfxVk.device, &info, nullptr, &s_cache) != VK_SUCCESS)
			s_cache = VK_NULL_HANDLE;  // made without one
	}
	s_idle = idle;
	s_stopping = 0;
	s_pace = GFXVK_PACE_LOADING;
	if (!GfxVkPlatform_CreateSemaphore(&s_work))
		return;
	if (!GfxVkPlatform_CreateSemaphore(&s_made))
	{
		GfxVkPlatform_DestroySemaphore(&s_work);
		return;
	}
	for (u32 i = 0; i < threads && i < MAX_THREADS; i++)
	{
		if (!GfxVkPlatform_StartThread(&s_threads[i], RunThread, (void *)(size_t)i))
			break;
		s_threadCount = i + 1;
	}
	if (!s_threadCount)
	{
		GfxVkPlatform_DestroySemaphore(&s_work);
		GfxVkPlatform_DestroySemaphore(&s_made);
	}
}

void GfxVkPipelines_SetPace(GfxVkPipelinePace pace)
{
	Lock();
	const GfxVkPipelinePace was = s_pace;
	s_pace = pace;
	Unlock();
	for (u32 i = 0; i < s_threadCount && (was == GFXVK_PACE_AWAITED) != (pace == GFXVK_PACE_AWAITED); i++)
		GfxVkPlatform_HurryThread(&s_threads[i], pace == GFXVK_PACE_AWAITED);
	if (was == GFXVK_PACE_PLAYING && pace != was && s_threadCount)
		GfxVkPlatform_Post(&s_work, s_threadCount);
}

void GfxVkPipelines_StopThreads()
{
	if (!s_threadCount)
		return;
	__atomic_store_n(&s_stopping, 1, __ATOMIC_RELEASE);
	GfxVkPlatform_Post(&s_work, s_threadCount);
	for (u32 i = 0; i < s_threadCount; i++)
		GfxVkPlatform_JoinThread(&s_threads[i]);
	s_threadCount = 0;
	GfxVkPlatform_DestroySemaphore(&s_work);
	GfxVkPlatform_DestroySemaphore(&s_made);
}

u32 GfxVkPipelines_Count()
{
	return s_pipelineCount;
}

u32 GfxVkPipelines_Pending(u32 urgencies)
{
	u32 count = 0;
	for (u32 i = 0; i < urgencies && i < GFXVK_URGENCIES; i++)
		count += __atomic_load_n(&s_pending[i], __ATOMIC_RELAXED);
	return count;
}

void *GfxVkPipelines_CacheData(u64 *size)
{
	size_t bytes = 0;
	if (!s_cache || vk.GetPipelineCacheData(gfxVk.device, s_cache, &bytes, nullptr) != VK_SUCCESS || !bytes)
		return nullptr;
	void *data = GfxVkPlatform_Alloc(bytes);
	// it may have grown since: then VK_INCOMPLETE, and what fits is a whole cache all the same
	if (data && vk.GetPipelineCacheData(gfxVk.device, s_cache, &bytes, data) < 0)
	{
		GfxVkPlatform_Free(data);
		data = nullptr;
	}
	*size = bytes;
	return data;
}

void GfxVkPipelines_Visit(void (*visit)(const GfxVkPipeline *pipeline, void *data), void *data)
{
	for (GfxVkPipeline *&slot : s_pipelines)
		if (const GfxVkPipeline *entry = __atomic_load_n(&slot, __ATOMIC_ACQUIRE))
			visit(entry, data);
}

void GfxVkPipelines_Shutdown()
{
	GfxVkPipelines_StopThreads();
	for (GfxVkPipeline *&entry : s_pipelines)
	{
		if (!entry)
			continue;
		if (entry->pipeline)
			vk.DestroyPipeline(gfxVk.device, entry->pipeline, nullptr);
		if (entry->layout)
			vk.DestroyPipelineLayout(gfxVk.device, entry->layout, nullptr);
		GfxVkPlatform_Free(entry);
		entry = nullptr;
	}
	s_pipelineCount = 0;
	memset(s_queues, 0, sizeof(s_queues));
	memset(s_pending, 0, sizeof(s_pending));
	memset(&gfxVkPipelineStats, 0, sizeof(gfxVkPipelineStats));
	if (s_cache)
		vk.DestroyPipelineCache(gfxVk.device, s_cache, nullptr);
	s_cache = VK_NULL_HANDLE;
}
