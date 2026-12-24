// Buffers, images, views and samplers (vk_device.h).

#include <string.h>

#include "vk_device.h"

static bool CreateBuffer(GfxVkBuffer *buffer, VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags properties)
{
	memset(buffer, 0, sizeof(*buffer));
	VkBufferCreateInfo info = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
	info.size = size;
	info.usage = usage;
	info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	VkResult result = vk.CreateBuffer(gfxVk.device, &info, nullptr, &buffer->buffer);
	if (result != VK_SUCCESS)
	{
		GfxVk_SetError("vkCreateBuffer", result);
		return false;
	}
	VkMemoryRequirements requirements;
	vk.GetBufferMemoryRequirements(gfxVk.device, buffer->buffer, &requirements);
	// memory the CPU caches is only a wish: Vulkan promises a buffer visible and coherent memory, not that
	bool found = false;
	for (u32 i = 0; i < gfxVk.memory.memoryTypeCount; i++)
		found |= requirements.memoryTypeBits >> i & 1
			&& (gfxVk.memory.memoryTypes[i].propertyFlags & properties) == properties;
	if (!found)
		properties &= ~(VkMemoryPropertyFlags)VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
	if (!GfxVkMemory_Alloc(&requirements, properties, &buffer->allocation))
	{
		vk.DestroyBuffer(gfxVk.device, buffer->buffer, nullptr);
		buffer->buffer = VK_NULL_HANDLE;
		return false;
	}
	result = vk.BindBufferMemory(gfxVk.device, buffer->buffer, buffer->allocation.memory, buffer->allocation.offset);
	if (result != VK_SUCCESS)
	{
		GfxVk_SetError("vkBindBufferMemory", result);
		return false;
	}
	buffer->size = size;
	buffer->usage = usage;
	return true;
}

static const VkMemoryPropertyFlags HOST_MEMORY = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;

bool GfxVkBuffer_Create(GfxVkBuffer *buffer, VkDeviceSize size, VkBufferUsageFlags usage, bool hostVisible)
{
	return CreateBuffer(buffer, size, usage,
		hostVisible ? HOST_MEMORY : (VkMemoryPropertyFlags)VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
}

bool GfxVkBuffer_CreateReadBack(GfxVkBuffer *buffer, VkDeviceSize size)
{
	return CreateBuffer(buffer, size, VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, HOST_MEMORY | VK_MEMORY_PROPERTY_HOST_CACHED_BIT);
}

static VkImageAspectFlags AspectOf(VkFormat format)
{
	switch (format)
	{
	case VK_FORMAT_D16_UNORM:
	case VK_FORMAT_D32_SFLOAT:
	case VK_FORMAT_X8_D24_UNORM_PACK32:
		return VK_IMAGE_ASPECT_DEPTH_BIT;
	case VK_FORMAT_D24_UNORM_S8_UINT:
	case VK_FORMAT_D32_SFLOAT_S8_UINT:
	case VK_FORMAT_D16_UNORM_S8_UINT:
		return VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT;
	default:
		return VK_IMAGE_ASPECT_COLOR_BIT;
	}
}

static VkImageView CreateView(const GfxVkImage *image, VkImageViewType type, VkFormat format,
	VkComponentMapping components, const VkImageSubresourceRange *range)
{
	VkImageViewCreateInfo info = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
	info.image = image->image;
	info.viewType = type;
	info.format = format;
	info.components = components;
	info.subresourceRange = *range;
	VkImageView view = VK_NULL_HANDLE;
	VkResult result = vk.CreateImageView(gfxVk.device, &info, nullptr, &view);
	if (result != VK_SUCCESS)
		GfxVk_SetError("vkCreateImageView", result);
	return view;
}

VkImageView GfxVkImage_CreateView(GfxVkImage *image, VkImageViewType type, u32 firstMip, u32 mipCount,
	u32 firstLayer, u32 layerCount)
{
	// attachments use both aspects of a depth-stencil image
	const VkImageSubresourceRange range = {image->aspect, firstMip, mipCount, firstLayer, layerCount};
	return CreateView(image, type, image->format, {}, &range);
}

bool GfxVkImage_Create(GfxVkImage *image, const GfxVkImageParms *parms)
{
	memset(image, 0, sizeof(*image));
	VkImageCreateInfo info = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
	const bool volume = parms->volume || parms->depth > 1;
	info.imageType = volume ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
	info.format = parms->format;
	info.extent.width = parms->width;
	info.extent.height = parms->height;
	info.extent.depth = parms->depth;
	info.mipLevels = parms->mipLevels;
	info.arrayLayers = parms->arrayLayers;
	info.samples = parms->samples;
	info.tiling = VK_IMAGE_TILING_OPTIMAL;
	info.usage = parms->usage;
	info.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	info.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
	if (parms->cube)
		info.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
	const VkFormat textureFormat = parms->textureFormat ? parms->textureFormat : parms->format;
	// Every format a view of it has, so that the GPU can still keep it compressed.
	const VkFormat all[4] = {parms->format, textureFormat, parms->srgbTextureFormat, parms->srgbTargetFormat};
	VkFormat formats[4];
	VkImageFormatListCreateInfo list = {VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO};
	list.pViewFormats = formats;
	for (VkFormat format : all)
	{
		bool known = format == VK_FORMAT_UNDEFINED;
		for (u32 i = 0; i < list.viewFormatCount; i++)
			known |= formats[i] == format;
		if (!known)
			formats[list.viewFormatCount++] = format;
	}
	if (list.viewFormatCount > 1)
	{
		info.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
		info.pNext = &list;
	}
	VkResult result = vk.CreateImage(gfxVk.device, &info, nullptr, &image->image);
	if (result != VK_SUCCESS)
	{
		GfxVk_SetError("vkCreateImage", result);
		return false;
	}
	VkMemoryRequirements requirements;
	vk.GetImageMemoryRequirements(gfxVk.device, image->image, &requirements);
	if (!GfxVkMemory_Alloc(&requirements, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, &image->allocation))
	{
		vk.DestroyImage(gfxVk.device, image->image, nullptr);
		image->image = VK_NULL_HANDLE;
		return false;
	}
	result = vk.BindImageMemory(gfxVk.device, image->image, image->allocation.memory, image->allocation.offset);
	if (result != VK_SUCCESS)
	{
		GfxVk_SetError("vkBindImageMemory", result);
		return false;
	}
	image->format = parms->format;
	image->extent = info.extent;
	image->mipLevels = parms->mipLevels;
	image->arrayLayers = parms->arrayLayers;
	image->samples = parms->samples;
	image->aspect = AspectOf(parms->format);
	image->usage = parms->usage;
	image->layout = VK_IMAGE_LAYOUT_UNDEFINED;
	image->ownsImage = true;
	const VkImageViewType type = volume ? VK_IMAGE_VIEW_TYPE_3D
		: parms->cube ? (parms->arrayLayers > 6 ? VK_IMAGE_VIEW_TYPE_CUBE_ARRAY : VK_IMAGE_VIEW_TYPE_CUBE)
		: parms->arrayLayers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D;
	image->viewType = type;
	image->view = GfxVkImage_CreateView(image, type, 0, parms->mipLevels, 0, parms->arrayLayers);
	image->textureView = image->view;
	const VkComponentMapping *map = &parms->components;
	const bool mapped = map->r || map->g || map->b || map->a;
	// a shader reads one aspect: of a depth-stencil image, the depth
	const bool twoAspects = image->aspect == (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT);
	if (image->view && parms->usage & VK_IMAGE_USAGE_SAMPLED_BIT && (mapped || twoAspects || textureFormat != parms->format))
	{
		const VkImageSubresourceRange range = {twoAspects ? (VkImageAspectFlags)VK_IMAGE_ASPECT_DEPTH_BIT : image->aspect,
			0, parms->mipLevels, 0, parms->arrayLayers};
		image->textureView = CreateView(image, type, textureFormat, *map, &range);
	}
	if (image->view && parms->usage & VK_IMAGE_USAGE_SAMPLED_BIT && parms->srgbTextureFormat)
	{
		const VkImageSubresourceRange range = {image->aspect, 0, parms->mipLevels, 0, parms->arrayLayers};
		image->srgbTextureView = CreateView(image, type, parms->srgbTextureFormat, *map, &range);
		if (!image->srgbTextureView)
			return false;
	}
	if (image->view && parms->srgbTargetFormat)
	{
		const VkImageSubresourceRange range = {image->aspect, 0, 1, 0, 1};
		image->srgbTargetFormat = parms->srgbTargetFormat;
		image->srgbTargetView = CreateView(image, VK_IMAGE_VIEW_TYPE_2D, parms->srgbTargetFormat, {}, &range);
		if (!image->srgbTargetView)
			return false;
	}
	return image->view && image->textureView;
}

// What the GPU may be doing with an image in a layout: the pipeline stages and the kinds of access. A transition
// waits for the old layout's and makes the image available to the new one's, and nothing wider than that.
struct LayoutUse
{
	VkPipelineStageFlags2 stages;
	VkAccessFlags2 access;
};

static LayoutUse UseOf(VkImageLayout layout)
{
	const VkPipelineStageFlags2 shaders = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT
		| VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT
		| (gfxVk.enabled.tessellationShader ? VK_PIPELINE_STAGE_2_TESSELLATION_CONTROL_SHADER_BIT
			| VK_PIPELINE_STAGE_2_TESSELLATION_EVALUATION_SHADER_BIT : 0)
		| (gfxVk.enabled.geometryShader ? VK_PIPELINE_STAGE_2_GEOMETRY_SHADER_BIT : 0);
	const VkPipelineStageFlags2 depth = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT
		| VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
	switch (layout)
	{
	case VK_IMAGE_LAYOUT_UNDEFINED:
		return {VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE};
	case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
		return {VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
			VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT};
	case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
		return {depth, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT};
	case VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL:
		return {depth | shaders, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_SHADER_READ_BIT};
	case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
		return {shaders, VK_ACCESS_2_SHADER_READ_BIT};
	case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
		return {VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_RESOLVE_BIT,
			VK_ACCESS_2_TRANSFER_READ_BIT};
	case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
		return {VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_BLIT_BIT | VK_PIPELINE_STAGE_2_RESOLVE_BIT
			| VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT};
	case VK_IMAGE_LAYOUT_PRESENT_SRC_KHR:
		return {VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE};
	default:  // GENERAL: read and written by shaders (storage images), cleared and copied
		return {shaders | VK_PIPELINE_STAGE_2_COPY_BIT | VK_PIPELINE_STAGE_2_CLEAR_BIT,
			VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_READ_BIT
			| VK_ACCESS_2_TRANSFER_WRITE_BIT};
	}
}

void GfxVkImage_Transition(VkCommandBuffer cmd, GfxVkImage *image, VkImageLayout layout)
{
	// Clears and copies into an image one after the other need an order too.
	if (image->layout == layout && layout != VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL)
		return;
	const LayoutUse from = UseOf(image->layout);
	const LayoutUse to = UseOf(layout);
	VkImageMemoryBarrier2 barrier = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
	barrier.srcStageMask = from.stages;
	barrier.srcAccessMask = from.access;
	barrier.dstStageMask = to.stages;
	barrier.dstAccessMask = to.access;
	barrier.oldLayout = image->layout;
	barrier.newLayout = layout;
	barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	barrier.image = image->image;
	barrier.subresourceRange.aspectMask = image->aspect;
	barrier.subresourceRange.levelCount = VK_REMAINING_MIP_LEVELS;
	barrier.subresourceRange.layerCount = VK_REMAINING_ARRAY_LAYERS;
	VkDependencyInfo dependency = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
	dependency.imageMemoryBarrierCount = 1;
	dependency.pImageMemoryBarriers = &barrier;
	vk.CmdPipelineBarrier2(cmd, &dependency);
	image->layout = layout;
}

VkSampler GfxVkSampler_Create(const VkSamplerCreateInfo *info)
{
	VkSampler sampler = VK_NULL_HANDLE;
	VkResult result = vk.CreateSampler(gfxVk.device, info, nullptr, &sampler);
	if (result != VK_SUCCESS)
		GfxVk_SetError("vkCreateSampler", result);
	return sampler;
}
