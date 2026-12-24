// Shaders, state objects and the pipeline cache (gfx_device.h).
//
// Direct3D takes a draw's state piece by piece (Direct3D 9 as render states, one at a time); Vulkan wants one pipeline that already
// contains the shaders, the vertex layout and the blend, depth and rasterizer state, built for the target formats
// in use. The game keeps few distinct states (its state objects are made once from material state bits and shared),
// so pipelines are found by the identities of the objects in force and built the first time a combination is drawn.

#include <string.h>

#include "gfx_device.h"
#include "sm3_spirv.h"
#include "vk_platform.h"

enum
{
	PIPELINE_TABLE = 65536,  // slots, a power of two; filled to at most half (shaders, and so these, live on from map to map)
};

static GfxVkPipeline *s_pipelines[PIPELINE_TABLE];
static u32 s_pipelineCount;
static volatile char s_pipelineLock;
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

void GfxVkShader_Destroy(GfxVkShader *shader)
{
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

static u32 HashKey(const GfxVkPipelineKey *key)
{
	const u8 *bytes = (const u8 *)key;
	u32 hash = 2166136261u;
	for (u32 i = 0; i < sizeof(*key); i++)
		hash = (hash ^ bytes[i]) * 16777619u;
	return hash;
}

static bool HasStencil(VkFormat format)
{
	return format == VK_FORMAT_D24_UNORM_S8_UINT || format == VK_FORMAT_D32_SFLOAT_S8_UINT
		|| format == VK_FORMAT_D16_UNORM_S8_UINT;
}

static GfxVkPipeline *BuildPipeline(const GfxVkPipelineKey *key, const GfxVkShader *const *shaders,
	const GfxVkVertexLayout *layout, const GfxVkBlendState *blend, const GfxVkDepthStencilState *depthStencil,
	const GfxVkRasterizerState *rasterizer)
{
	GfxVkPipeline *entry = (GfxVkPipeline *)GfxVkPlatform_Alloc(sizeof(GfxVkPipeline));
	if (!entry)
		return nullptr;
	entry->key = *key;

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
		stage->module = shaders[i]->module;
		stage->pName = "main";
		stage->pSpecializationInfo = shaders[i]->pixelVariants ? &variant : nullptr;
	}
	VkPipelineLayoutCreateInfo layoutInfo = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
	layoutInfo.setLayoutCount = GFXVK_GRAPHICS_STAGES;
	layoutInfo.pSetLayouts = sets;
	VkResult result = vk.CreatePipelineLayout(gfxVk.device, &layoutInfo, nullptr, &entry->layout);
	if (result != VK_SUCCESS)
	{
		GfxVk_SetError("vkCreatePipelineLayout", result);
		return nullptr;
	}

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
	raster.depthClampEnable = !rasterizer->depthClip && gfxVk.enabled.depthClamp;
	raster.polygonMode = gfxVk.enabled.fillModeNonSolid ? rasterizer->polygonMode : VK_POLYGON_MODE_FILL;
	raster.cullMode = rasterizer->cullMode;
	// the viewport is flipped (GfxDevice::SetViewport), so winding on screen is Direct3D's
	raster.frontFace = rasterizer->frontCounterClockwise ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE;
	raster.depthBiasEnable = rasterizer->depthBias != 0.0f || rasterizer->slopeScaledDepthBias != 0.0f;
	raster.depthBiasConstantFactor = rasterizer->depthBias;
	raster.depthBiasClamp = gfxVk.enabled.depthBiasClamp ? rasterizer->depthBiasClamp : 0.0f;
	raster.depthBiasSlopeFactor = rasterizer->slopeScaledDepthBias;
	raster.lineWidth = 1.0f;

	VkPipelineMultisampleStateCreateInfo multisample = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
	multisample.rasterizationSamples = (VkSampleCountFlagBits)key->samples;
	multisample.alphaToCoverageEnable = blend->alphaToCoverage;

	VkPipelineDepthStencilStateCreateInfo depth = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
	depth.depthTestEnable = depthStencil->depthTest;
	depth.depthWriteEnable = depthStencil->depthWrite;
	depth.depthCompareOp = depthStencil->depthCompare;
	depth.stencilTestEnable = depthStencil->stencilTest;
	depth.front = depthStencil->front;
	depth.back = depthStencil->back;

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
		VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE};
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
	result = vk.CreateGraphicsPipelines(gfxVk.device, VK_NULL_HANDLE, 1, &info, nullptr, &entry->pipeline);
	if (result != VK_SUCCESS)
	{
		GfxVk_SetError("vkCreateGraphicsPipelines", result);
		return nullptr;
	}
	return entry;
}

const GfxVkPipeline *GfxVkPipeline_Get(const GfxVkPipelineKey *key, const GfxVkShader *const *shaders,
	const GfxVkVertexLayout *layout, const GfxVkBlendState *blend, const GfxVkDepthStencilState *depthStencil,
	const GfxVkRasterizerState *rasterizer)
{
	const u32 mask = PIPELINE_TABLE - 1;
	u32 slot = HashKey(key) & mask;
	while (__atomic_test_and_set(&s_pipelineLock, __ATOMIC_ACQUIRE))
		;
	const GfxVkPipeline *found = nullptr;
	for (;; slot = (slot + 1) & mask)
	{
		GfxVkPipeline *entry = s_pipelines[slot];
		if (!entry)
			break;
		if (!memcmp(&entry->key, key, sizeof(*key)))
		{
			found = entry;
			break;
		}
	}
	if (!found)
	{
		if (s_pipelineCount >= PIPELINE_TABLE / 2)
		{
			GfxVk_SetError("the pipeline table is full", 0);
		}
		else
		{
			// Built under the lock: a second thread wanting the same new pipeline waits for it instead of
			// building it twice. First use of a state combination is the only time this is slow.
			GfxVkPipeline *built = BuildPipeline(key, shaders, layout, blend, depthStencil, rasterizer);
			if (built)
			{
				s_pipelines[slot] = built;
				s_pipelineCount++;
				found = built;
			}
		}
	}
	__atomic_clear(&s_pipelineLock, __ATOMIC_RELEASE);
	return found;
}

u32 GfxVkPipelines_Count()
{
	return s_pipelineCount;
}

void GfxVkPipelines_Shutdown()
{
	for (u32 i = 0; i < PIPELINE_TABLE; i++)
	{
		GfxVkPipeline *entry = s_pipelines[i];
		if (!entry)
			continue;
		vk.DestroyPipeline(gfxVk.device, entry->pipeline, nullptr);
		vk.DestroyPipelineLayout(gfxVk.device, entry->layout, nullptr);
		GfxVkPlatform_Free(entry);
		s_pipelines[i] = nullptr;
	}
	s_pipelineCount = 0;
}
