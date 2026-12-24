// The device the renderer draws with, on Vulkan (gfx_device.h).

#include <string.h>

#include "gfx_device.h"
#include "gfx_wide.h"

void GfxDevice::Begin(VkCommandBuffer commands)
{
	memset(this, 0, sizeof(*this));
	cmd = commands;
	topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	pixelVariant.alphaFunc = VK_COMPARE_OP_ALWAYS;
	pipelineDirty = viewportDirty = scissorDirty = stencilDirty = topologyDirty = statesDirty = statesUnknown = true;
	vertexDirty = indexDirty = imagesDirty = true;
	for (u32 i = 0; i < GFXVK_STAGES; i++)
		bindings[i].dirty = true;
}

void GfxDevice::Continue(VkCommandBuffer commands)
{
	cmd = commands;
	pipeline = nullptr;
	boundPipeline = VK_NULL_HANDLE;
	boundLayout = VK_NULL_HANDLE;
	pipelineDirty = viewportDirty = scissorDirty = stencilDirty = topologyDirty = statesDirty = statesUnknown = true;
	vertexDirty = indexDirty = imagesDirty = true;
	for (u32 i = 0; i < GFXVK_STAGES; i++)
		bindings[i].dirty = true;
}

void GfxDevice::End()
{
	EndRendering();
	cmd = VK_NULL_HANDLE;
}

// ---- targets -----------------------------------------------------------------------------------------------
void GfxDevice::SetRenderTargets(u32 count, GfxVkImage *const *images, GfxVkImage *depthImage)
{
	bool same = count == colorCount && depthImage == depth;
	for (u32 i = 0; same && i < count; i++)
		same = images[i] == color[i];
	if (same)
		return;
	EndRendering();
	colorCount = count;
	for (u32 i = 0; i < GFXVK_MAX_COLOR_TARGETS; i++)
		color[i] = i < count ? images[i] : nullptr;
	depth = depthImage;
	pipelineDirty = true;  // the formats are part of the pipeline
	imagesDirty = true;    // a target may be bound as a texture: its slot reads nothing while it is, and it again after
	for (u32 i = 0; i < GFXVK_GRAPHICS_STAGES; i++)
		bindings[i].dirty = true;
}

void GfxDevice::SetSrgbWrite(bool enable)
{
	if (srgbWrite == enable)
		return;
	srgbWrite = enable;
	for (u32 i = 0; i < colorCount; i++)
	{
		if (!color[i]->srgbTargetView)
			continue;
		EndRendering();
		pipelineDirty = true;  // the target's format is part of the pipeline
	}
}

void GfxDevice::EndSegment()
{
	if (segment)
	{
		GfxVkOcclusion_EndSegment(cmd);
		segment = false;
	}
}

void GfxDevice::OpenOcclusion(GfxVkOcclusion *query)
{
	EndSegment();
	GfxVkOcclusion_Open(query);
}

void GfxDevice::CloseOcclusion(GfxVkOcclusion *query)
{
	EndSegment();
	GfxVkOcclusion_Close(query);
}

void GfxDevice::EndRendering()
{
	if (rendering)
	{
		EndSegment();
		vk.CmdEndRendering(cmd);
		rendering = false;
	}
}

// The target's second image, when draws write it too.
GfxVkImage *GfxDevice::Wide() const
{
	return gfxVk.wideTargets && colorCount == 1 && color[0]->wide ? &color[0]->wide->color : nullptr;
}

bool GfxDevice::BeginRendering()
{
	if (rendering)
		return true;
	VkRenderingAttachmentInfo colorInfo[GFXVK_MAX_COLOR_TARGETS];
	area.width = area.height = 0xFFFFFFFF;
	for (u32 i = 0; i < colorCount; i++)
	{
		GfxVkImage_Transition(cmd, color[i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		memset(&colorInfo[i], 0, sizeof(colorInfo[i]));
		colorInfo[i].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		colorInfo[i].imageView = srgbWrite && color[i]->srgbTargetView ? color[i]->srgbTargetView : color[i]->view;
		colorInfo[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		colorInfo[i].loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
		colorInfo[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		if (color[i]->extent.width < area.width)
			area.width = color[i]->extent.width;
		if (color[i]->extent.height < area.height)
			area.height = color[i]->extent.height;
	}
	GfxVkImage *const wide = Wide();
	if (wide)
	{
		GfxVkImage_Transition(cmd, wide, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
		colorInfo[1] = colorInfo[0];
		colorInfo[1].imageView = wide->view;
	}
	VkRenderingAttachmentInfo depthInfo = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
	if (depth)
	{
		GfxVkImage_Transition(cmd, depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
		depthInfo.imageView = depth->view;
		depthInfo.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		depthInfo.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
		depthInfo.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		if (depth->extent.width < area.width)
			area.width = depth->extent.width;
		if (depth->extent.height < area.height)
			area.height = depth->extent.height;
	}
	if (!colorCount && !depth)
	{
		GfxVk_SetError("a draw with no render target", 0);
		return false;
	}
	VkRenderingInfo info = {VK_STRUCTURE_TYPE_RENDERING_INFO};
	info.renderArea.extent = area;
	info.layerCount = 1;
	info.colorAttachmentCount = colorCount + (wide ? 1 : 0);
	info.pColorAttachments = colorInfo;
	info.pDepthAttachment = depth ? &depthInfo : nullptr;
	info.pStencilAttachment = depth && (depth->aspect & VK_IMAGE_ASPECT_STENCIL_BIT) ? &depthInfo : nullptr;
	vk.CmdBeginRendering(cmd, &info);
	rendering = true;
	renderPasses++;
	// dynamic state does not survive into a new render pass instance on every driver: set it again
	viewportDirty = scissorDirty = stencilDirty = topologyDirty = statesDirty = statesUnknown = true;
	return true;
}

// Direct3D clears a view whether or not it is bound, so these stand apart from the render pass: any pass in
// progress is ended (the next draw resumes it, keeping what was drawn).
void GfxDevice::ClearColor(GfxVkImage *image, const float *rgba)
{
	EndRendering();
	GfxVkImage_Transition(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	VkClearColorValue value;
	memcpy(value.float32, rgba, sizeof(value.float32));
	VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0,
		VK_REMAINING_ARRAY_LAYERS};
	vk.CmdClearColorImage(cmd, image->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &value, 1, &range);
	imagesDirty = true;
	if (image->wide && gfxVk.wideTargets)
	{
		image->wide->settled = true;
		image->wide->graded = image->wide->linearMade = false;
		ClearColor(&image->wide->color, rgba);
	}
}

void GfxDevice::ClearDepthStencil(GfxVkImage *image, bool clearDepth, float depthValue, bool clearStencil,
	u8 stencil)
{
	VkImageAspectFlags aspects = 0;
	if (clearDepth)
		aspects |= VK_IMAGE_ASPECT_DEPTH_BIT;
	if (clearStencil)
		aspects |= VK_IMAGE_ASPECT_STENCIL_BIT;
	aspects &= image->aspect;
	if (!aspects)
		return;
	EndRendering();
	GfxVkImage_Transition(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	VkClearDepthStencilValue value = {depthValue, stencil};
	VkImageSubresourceRange range = {aspects, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
	vk.CmdClearDepthStencilImage(cmd, image->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &value, 1, &range);
	imagesDirty = true;
}

bool GfxDevice::ClearTargets(VkImageAspectFlags aspects, const float *rgba, float depthValue, u8 stencil,
	const VkRect2D *rects, u32 count)
{
	const VkImageAspectFlags depthAspects = depth
		? aspects & depth->aspect & (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT) : 0;
	VkClearAttachment clears[GFXVK_MAX_COLOR_TARGETS + 1];
	u32 clearCount = 0;
	const bool clearsColor = aspects & VK_IMAGE_ASPECT_COLOR_BIT && colorCount;
	for (u32 i = 0; clearsColor && i < colorCount; i++)
	{
		VkClearAttachment *clear = &clears[clearCount++];
		clear->aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		clear->colorAttachment = i;
		memcpy(clear->clearValue.color.float32, rgba, sizeof(clear->clearValue.color.float32));
	}
	if (clearsColor && Wide())
	{
		clears[clearCount] = clears[0];
		clears[clearCount++].colorAttachment = 1;
		color[0]->wide->graded = color[0]->wide->linearMade = false;
	}
	if (depthAspects)
	{
		VkClearAttachment *clear = &clears[clearCount++];
		clear->aspectMask = depthAspects;
		clear->colorAttachment = 0;
		clear->clearValue.depthStencil = {depthValue, stencil};
	}
	if (!clearCount || !count)
		return true;
	// a target viewed as sRGB would convert the colour as it is cleared
	const bool srgb = srgbWrite;
	if (clearsColor)
		SetSrgbWrite(false);
	EndSegment();
	if (!BeginRendering())
		return false;
	for (u32 done = 0; done < count; )
	{
		VkClearRect clearRects[32];
		u32 n = 0;
		for (; done < count && n < 32; done++)
		{
			// only what the render pass covers may be named
			const VkRect2D *rect = &rects[done];
			if (rect->offset.x < 0 || rect->offset.y < 0 || (u32)rect->offset.x >= area.width
				|| (u32)rect->offset.y >= area.height || !rect->extent.width || !rect->extent.height)
				continue;
			VkClearRect *out = &clearRects[n++];
			*out = {*rect, 0, 1};
			if (out->rect.extent.width > area.width - (u32)rect->offset.x)
				out->rect.extent.width = area.width - (u32)rect->offset.x;
			if (out->rect.extent.height > area.height - (u32)rect->offset.y)
				out->rect.extent.height = area.height - (u32)rect->offset.y;
		}
		if (n)
			vk.CmdClearAttachments(cmd, clearCount, clears, n, clearRects);
	}
	SetSrgbWrite(srgb);
	return true;
}

// ---- copies ------------------------------------------------------------------------------------------------
static bool SameSize(const VkRect2D *a, const VkRect2D *b)
{
	return a->extent.width == b->extent.width && a->extent.height == b->extent.height;
}

static bool Inside(const VkRect2D *rect, const GfxVkImage *image)
{
	return rect->offset.x >= 0 && rect->offset.y >= 0 && rect->extent.width && rect->extent.height
		&& (u32)rect->offset.x + rect->extent.width <= image->extent.width
		&& (u32)rect->offset.y + rect->extent.height <= image->extent.height;
}

static bool Whole(const VkRect2D *rect, const GfxVkImage *image)
{
	return Inside(rect, image) && rect->extent.width == image->extent.width && rect->extent.height == image->extent.height;
}

static VkFormatFeatureFlags FeaturesOf(VkFormat format)
{
	VkFormatProperties properties;
	vk.GetPhysicalDeviceFormatProperties(gfxVk.gpu, format, &properties);
	return properties.optimalTilingFeatures;
}

bool GfxDevice::CopyRect(GfxVkImage *from, const VkRect2D *fromRect, GfxVkImage *to, const VkRect2D *toRect, VkFilter filter)
{
	if (from == to || from->aspect != to->aspect || !Inside(fromRect, from) || !Inside(toRect, to))
		return false;
	const bool asIs = from->format == to->format && SameSize(fromRect, toRect);
	const bool resolves = from->samples != VK_SAMPLE_COUNT_1_BIT && to->samples == VK_SAMPLE_COUNT_1_BIT;
	if (resolves && (!asIs || from->aspect != VK_IMAGE_ASPECT_COLOR_BIT))
		return false;
	if (!resolves && from->samples != to->samples)
		return false;
	// images of several samples, and depth, are only copied whole
	if ((from->samples != VK_SAMPLE_COUNT_1_BIT || from->aspect != VK_IMAGE_ASPECT_COLOR_BIT) && !resolves
		&& (!asIs || !Whole(fromRect, from) || !Whole(toRect, to)))
		return false;
	if (!asIs)
	{
		const VkFormatFeatureFlags wanted = VK_FORMAT_FEATURE_BLIT_SRC_BIT
			| (filter == VK_FILTER_LINEAR ? VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT : 0);
		if ((FeaturesOf(from->format) & wanted) != wanted || !(FeaturesOf(to->format) & VK_FORMAT_FEATURE_BLIT_DST_BIT))
			return false;
	}
	EndRendering();
	GfxVkImage_Transition(cmd, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
	GfxVkImage_Transition(cmd, to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	const VkImageSubresourceLayers layers = {from->aspect, 0, 0, 1};
	const VkOffset3D fromOffset = {fromRect->offset.x, fromRect->offset.y, 0};
	const VkOffset3D toOffset = {toRect->offset.x, toRect->offset.y, 0};
	const VkExtent3D extent = {fromRect->extent.width, fromRect->extent.height, 1};
	if (resolves)
	{
		const VkImageResolve region = {layers, fromOffset, layers, toOffset, extent};
		vk.CmdResolveImage(cmd, from->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to->image,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
	}
	else if (asIs)
	{
		const VkImageCopy region = {layers, fromOffset, layers, toOffset, extent};
		vk.CmdCopyImage(cmd, from->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to->image,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
	}
	else
	{
		const VkOffset3D fromEnd = {fromOffset.x + (int)extent.width, fromOffset.y + (int)extent.height, 1};
		const VkOffset3D toEnd = {toOffset.x + (int)toRect->extent.width, toOffset.y + (int)toRect->extent.height, 1};
		const VkImageBlit region = {layers, {fromOffset, fromEnd}, layers, {toOffset, toEnd}};
		vk.CmdBlitImage(cmd, from->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to->image,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region, filter);
	}
	imagesDirty = true;
	return true;
}

// Vulkan has no command to resolve depth: a render pass does it as it ends. That write is made by the colour output
// stage, whatever the image, which the layouts' own barriers don't wait for.
bool GfxDevice::ResolveDepthStencil(GfxVkImage *from, GfxVkImage *to)
{
	if (from->format != to->format || !(from->aspect & VK_IMAGE_ASPECT_DEPTH_BIT) || from->samples == VK_SAMPLE_COUNT_1_BIT
		|| to->samples != VK_SAMPLE_COUNT_1_BIT || from->extent.width != to->extent.width
		|| from->extent.height != to->extent.height)
		return false;
	EndRendering();
	GfxVkImage_Transition(cmd, from, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
	GfxVkImage_Transition(cmd, to, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
	VkMemoryBarrier2 barrier = {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
	barrier.srcStageMask = VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
	barrier.srcAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
	barrier.dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
	barrier.dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
	VkDependencyInfo dependency = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
	dependency.memoryBarrierCount = 1;
	dependency.pMemoryBarriers = &barrier;
	vk.CmdPipelineBarrier2(cmd, &dependency);
	VkRenderingAttachmentInfo attachment = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
	attachment.imageView = from->view;
	attachment.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	attachment.resolveMode = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
	attachment.resolveImageView = to->view;
	attachment.resolveImageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	attachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
	attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
	VkRenderingInfo info = {VK_STRUCTURE_TYPE_RENDERING_INFO};
	info.renderArea.extent = {from->extent.width, from->extent.height};
	info.layerCount = 1;
	info.pDepthAttachment = &attachment;
	info.pStencilAttachment = from->aspect & VK_IMAGE_ASPECT_STENCIL_BIT ? &attachment : nullptr;
	vk.CmdBeginRendering(cmd, &info);
	vk.CmdEndRendering(cmd);
	barrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
	barrier.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
	barrier.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	barrier.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
	vk.CmdPipelineBarrier2(cmd, &dependency);
	imagesDirty = true;
	return true;
}

// ---- state -------------------------------------------------------------------------------------------------
// The viewport is given Direct3D's way (y down from the top-left, clip-space y up). Vulkan's clip-space y points
// down, so the viewport is flipped with a negative height: the same pixels, and triangles keep their winding.
void GfxDevice::SetViewport(const int *rect, float minDepth, float maxDepth)
{
	const float center = wholePixelCenters ? 0.5f : 0.0f;
	if (viewport.x == (float)rect[0] + center && viewport.y == (float)rect[1] + (float)rect[3] + center
		&& viewport.width == (float)rect[2] && viewport.height == -(float)rect[3] && viewport.minDepth == minDepth
		&& viewport.maxDepth == maxDepth)
		return;
	viewport.x = (float)rect[0] + center;
	viewport.y = (float)rect[1] + (float)rect[3] + center;
	viewport.width = (float)rect[2];
	viewport.height = -(float)rect[3];
	viewport.minDepth = minDepth;
	viewport.maxDepth = maxDepth;
	viewportDirty = true;
}

void GfxDevice::SetPixelCenters(bool whole)
{
	if (wholePixelCenters == whole)
		return;
	wholePixelCenters = whole;
	const float move = whole ? 0.5f : -0.5f;
	viewport.x += move;
	viewport.y += move;
	viewportDirty = true;
}

void GfxDevice::SetScissor(const int *rect)
{
	scissor.offset.x = rect[0];
	scissor.offset.y = rect[1];
	scissor.extent.width = (u32)rect[2];
	scissor.extent.height = (u32)rect[3];
	scissorDirty = true;
}

void GfxDevice::SetRenderStates(const GfxVkBlendState *newBlend, const GfxVkDepthStencilState *newDepthStencil,
	const GfxVkRasterizerState *newRasterizer, u8 newStencilRef)
{
	// the rest of the depth-stencil and rasterizer states is set between draws (FlushStates)
	pipelineDirty |= blend != newBlend || !rasterizer || rasterizer->polygonMode != newRasterizer->polygonMode
		|| rasterizer->depthClip != newRasterizer->depthClip;
	statesDirty |= depthStencil != newDepthStencil || rasterizer != newRasterizer;
	blend = newBlend;
	depthStencil = newDepthStencil;
	rasterizer = newRasterizer;
	if (stencilRef != newStencilRef)
	{
		stencilRef = newStencilRef;
		stencilDirty = true;
	}
}

void GfxDevice::SetPixelVariant(const GfxVkPixelVariant *variant)
{
	if (!memcmp(&pixelVariant, variant, sizeof(pixelVariant)))
		return;
	pixelVariant = *variant;
	pipelineDirty = true;
}

void GfxDevice::SetShader(GfxVkStage stage, const GfxVkShader *shader)
{
	if (shaders[stage] == shader)
		return;
	shaders[stage] = shader;
	bindings[stage].dirty = true;  // its descriptor set is laid out for the shader
	imagesDirty = true;
	if (stage != GFXVK_CS)
		pipelineDirty = true;
}

void GfxDevice::SetVertexLayout(const GfxVkVertexLayout *layout)
{
	if (vertexLayout != layout)
	{
		vertexLayout = layout;
		pipelineDirty = true;
		vertexDirty = true;
	}
}

static u32 TopologyClass(VkPrimitiveTopology topology)
{
	switch (topology)
	{
	case VK_PRIMITIVE_TOPOLOGY_POINT_LIST:
		return VK_PRIMITIVE_TOPOLOGY_POINT_LIST;
	case VK_PRIMITIVE_TOPOLOGY_LINE_LIST:
	case VK_PRIMITIVE_TOPOLOGY_LINE_STRIP:
	case VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY:
	case VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY:
		return VK_PRIMITIVE_TOPOLOGY_LINE_LIST;
	case VK_PRIMITIVE_TOPOLOGY_PATCH_LIST:
		return VK_PRIMITIVE_TOPOLOGY_PATCH_LIST;
	default:
		return VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
	}
}

void GfxDevice::SetTopology(VkPrimitiveTopology newTopology)
{
	if (topology == newTopology)
		return;
	if (TopologyClass(topology) != TopologyClass(newTopology))
		pipelineDirty = true;
	topology = newTopology;
	topologyDirty = true;
}

void GfxDevice::SetVertexBuffer(u32 stream, VkBuffer buffer, VkDeviceSize offset, u32 stride)
{
	if (vertexBuffer[stream] == buffer && vertexOffset[stream] == offset && vertexStride[stream] == stride)
		return;
	vertexBuffer[stream] = buffer;
	vertexOffset[stream] = offset;
	vertexStride[stream] = stride;
	vertexDirty = true;
}

void GfxDevice::SetIndexBuffer(VkBuffer buffer, VkDeviceSize offset, VkIndexType type)
{
	if (indexBuffer == buffer && indexOffset == offset && indexType == type)
		return;
	indexBuffer = buffer;
	indexOffset = offset;
	indexType = type;
	indexDirty = true;
}

// ---- bindings ----------------------------------------------------------------------------------------------
// The slot's offset is given as the set is bound, and isn't part of the set (GfxVkShader_CreateSm3).
static bool HasDynamicConstants(const GfxVkShader *shader, u32 slot)
{
	for (u32 i = 0; shader && i < shader->bindingCount && shader->bindings[i].binding <= slot; i++)
		if (shader->bindings[i].binding == slot)
			return shader->bindings[i].type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
	return false;
}

void GfxDevice::SetConstants(GfxVkStage stage, u32 slot, VkBuffer buffer, VkDeviceSize offset, VkDeviceSize range)
{
	GfxVkStageBindings *b = &bindings[stage];
	if (b->constantBuffer[slot] == buffer && b->constantRange[slot] == range)
	{
		if (b->constantOffset[slot] == offset)
			return;
		b->constantOffset[slot] = offset;
		if (HasDynamicConstants(shaders[stage], slot))
			b->unbound = true;
		else
			b->dirty = true;
		return;
	}
	b->constantBuffer[slot] = buffer;
	b->constantOffset[slot] = offset;
	b->constantRange[slot] = range;
	b->dirty = true;
}

bool GfxDevice::UploadStageConstants(GfxVkStage stage, u32 slot, const void *data, u32 size)
{
	GfxVkUpload upload;
	if (!GfxVkUpload_Alloc(size, gfxVk.properties.limits.minUniformBufferOffsetAlignment, &upload))
		return false;
	memcpy(upload.data, data, size);
	SetConstants(stage, slot, upload.buffer, upload.offset, size);
	return true;
}

bool GfxDevice::UploadConstants(u32 slot, const void *data, u32 size)
{
	GfxVkUpload upload;
	if (!GfxVkUpload_Alloc(size, gfxVk.properties.limits.minUniformBufferOffsetAlignment, &upload))
		return false;
	memcpy(upload.data, data, size);
	for (u32 stage = 0; stage < GFXVK_STAGES; stage++)
		SetConstants((GfxVkStage)stage, slot, upload.buffer, upload.offset, size);
	return true;
}

void GfxDevice::SetSampler(GfxVkStage stage, u32 slot, VkSampler sampler)
{
	if (bindings[stage].samplers[slot] == sampler)
		return;
	bindings[stage].samplers[slot] = sampler;
	bindings[stage].dirty = true;
}

static void SetView(GfxVkView *view, GfxVkImage *image, VkImageView imageView, GfxVkBuffer *buffer,
	VkDeviceSize offset, VkDeviceSize range)
{
	view->image = image;
	view->imageView = imageView;
	view->buffer = buffer;
	view->offset = offset;
	view->range = range;
}

static bool HoldsDepth(const GfxVkImage *image)
{
	return image && image->aspect & VK_IMAGE_ASPECT_DEPTH_BIT;
}

void GfxDevice::SetTexture(GfxVkStage stage, u32 slot, GfxVkImage *image, VkImageView view)
{
	const GfxVkView *bound = &bindings[stage].resources[slot];
	if (bound->image == image && bound->imageView == view && !bound->buffer)
		return;
	SetView(&bindings[stage].resources[slot], image, view, nullptr, 0, 0);
	bindings[stage].dirty = true;
	imagesDirty = true;
	if (stage == GFXVK_PS && slot < GFXVK_SAMPLER_SLOTS)
	{
		const u32 bit = 1u << slot;
		const u32 depths = HoldsDepth(image) ? depthTextures | bit : depthTextures & ~bit;
		pipelineDirty |= depths != depthTextures && shaders[GFXVK_PS] && shaders[GFXVK_PS]->depthSamplers & bit;
		depthTextures = depths;
	}
}

void GfxDevice::SetBuffer(GfxVkStage stage, u32 slot, GfxVkBuffer *buffer, VkDeviceSize offset, VkDeviceSize range)
{
	SetView(&bindings[stage].resources[slot], nullptr, VK_NULL_HANDLE, buffer, offset, range);
	bindings[stage].dirty = true;
}

void GfxDevice::SetUnorderedTexture(GfxVkStage stage, u32 slot, GfxVkImage *image, VkImageView view)
{
	SetView(&bindings[stage].unordered[slot], image, view, nullptr, 0, 0);
	bindings[stage].dirty = true;
	imagesDirty = true;
}

void GfxDevice::SetUnorderedBuffer(GfxVkStage stage, u32 slot, GfxVkBuffer *buffer, VkDeviceSize offset,
	VkDeviceSize range)
{
	SetView(&bindings[stage].unordered[slot], nullptr, VK_NULL_HANDLE, buffer, offset, range);
	bindings[stage].dirty = true;
}

static bool IsTarget(const GfxVkImage *image, GfxVkImage *const *color, u32 colorCount, const GfxVkImage *depth)
{
	if (image == depth)
		return true;
	for (u32 i = 0; i < colorCount; i++)
		if (color[i] == image)
			return true;
	return false;
}

// 2D, cube and volume textures: an image of one kind can't be bound where a shader reads another. (0, 1D, is a binding
// that didn't say: 2D.)
static u32 KindOf(VkImageViewType type)
{
	return type == VK_IMAGE_VIEW_TYPE_CUBE || type == VK_IMAGE_VIEW_TYPE_CUBE_ARRAY ? 1 : type == VK_IMAGE_VIEW_TYPE_3D ? 2 : 0;
}

// What a shader's sampled image binding reads. A texture of another kind than the shader reads (one left from the last
// shader, on a sampler this pass doesn't set) counts as none: Direct3D 9 defines nothing for it. A pixel shader converted from Direct3D 9 has two for a sampler that may
// have a depth texture, one to read and one to compare with: the texture is at the one for its format, and the other,
// which the shader then doesn't use, gets nothing.
static const GfxVkView *SampledView(const GfxVkShader *shader, const GfxVkStageBindings *bindings,
	const GfxVkShaderBinding *declared)
{
	const u32 binding = declared->binding;
	static const GfxVkView nothing = {};
	const u32 slot = binding - GFXVK_BINDING_RESOURCE;
	const u32 sampler = slot % GFXVK_SAMPLER_SLOTS;
	const bool either = slot < 2 * GFXVK_SAMPLER_SLOTS && shader->depthSamplers >> sampler & 1;
	const GfxVkView *view = &bindings->resources[either ? sampler : slot];
	if (view->image && KindOf(view->image->viewType) != KindOf(declared->viewType))
		return &nothing;
	if (!either)
		return view;
	return HoldsDepth(view->image) == (binding >= GFXVK_BINDING_DEPTH) ? view : &nothing;
}

// What the second drawing reads where the first reads a target (gfx_wide.h).
static GfxVkImage *SecondImage(const GfxVkView *view)
{
	GfxVkWide *wide = view->image->wide;
	return view->imageView == view->image->srgbTextureView ? &wide->linear : &wide->color;
}

static VkImageLayout ReadLayout(const GfxVkImage *image)
{
	return image->aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL
		: VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
}

// Puts every image the stages' shaders can reach into the layout they read it in. Vulkan allows no layout change
// inside a render pass, so when one is needed the pass is ended first (the draw resumes it). An image that is also
// a current render target is left alone: its slot reads the null image, as Direct3D unbinds such a view.
bool GfxDevice::PrepareImages(u32 firstStage, u32 stageCount)
{
	const bool graphics = firstStage != GFXVK_CS;
	for (u32 stage = firstStage; stage < firstStage + stageCount; stage++)
	{
		const GfxVkShader *shader = shaders[stage];
		if (!shader)
			continue;
		for (u32 i = 0; i < shader->bindingCount; i++)
		{
			const u32 binding = shader->bindings[i].binding;
			const VkDescriptorType type = shader->bindings[i].type;
			GfxVkImage *image = nullptr;
			VkImageLayout layout = VK_IMAGE_LAYOUT_GENERAL;
			if (type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE)
			{
				image = SampledView(shader, &bindings[stage], &shader->bindings[i])->image;
				if (image)
					layout = ReadLayout(image);
			}
			else if (type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE)
			{
				image = bindings[stage].unordered[binding - GFXVK_BINDING_UNORDERED].image;
			}
			if (image && graphics && IsTarget(image, color, colorCount, depth))
				continue;
			if (image && wideDraw == GFXVK_WIDE_SECOND && image->wide && type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE)
				image = SecondImage(SampledView(shader, &bindings[stage], &shader->bindings[i]));
			if (!image || image->layout == layout)
				continue;
			EndRendering();
			GfxVkImage_Transition(cmd, image, layout);
		}
	}
	return true;
}

static void BindSet(VkCommandBuffer cmd, VkPipelineBindPoint bindPoint, VkPipelineLayout layout, u32 index,
	const GfxVkShader *shader, GfxVkStageBindings *b)
{
	u32 offsets[GFXVK_CONSTANT_SLOTS];
	u32 count = 0;
	for (u32 i = 0; i < shader->bindingCount; i++)  // in the order of their binding numbers, as the converter gives them
		if (shader->bindings[i].type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC)
			offsets[count++] = (u32)b->constantOffset[shader->bindings[i].binding];
	vk.CmdBindDescriptorSets(cmd, bindPoint, layout, index, 1, &b->set, count, offsets);
	b->unbound = false;
}

bool GfxDevice::BindDescriptors(u32 firstStage, u32 stageCount, VkPipelineBindPoint bindPoint,
	VkPipelineLayout layout)
{
	const bool graphics = firstStage != GFXVK_CS;
	for (u32 stage = firstStage; stage < firstStage + stageCount; stage++)
	{
		const GfxVkShader *shader = shaders[stage];
		GfxVkStageBindings *b = &bindings[stage];
		if (!shader || (!b->dirty && !b->unbound))
			continue;
		if (!shader->bindingCount)
		{
			b->dirty = b->unbound = false;
			continue;
		}
		if (!b->dirty)
		{
			BindSet(cmd, bindPoint, layout, graphics ? stage : 0, shader, b);
			continue;
		}
		b->dirty = false;
		VkDescriptorSetAllocateInfo alloc = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
		alloc.descriptorPool = gfxVk.frames[gfxVk.frame].descriptors;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &shader->setLayout;
		VkDescriptorSet set;
		VkResult result = vk.AllocateDescriptorSets(gfxVk.device, &alloc, &set);
		if (result != VK_SUCCESS)
		{
			GfxVk_SetError("the frame's descriptor pool is full", result);
			return false;
		}
		VkWriteDescriptorSet writes[GFXVK_BINDINGS];
		VkDescriptorImageInfo images[GFXVK_BINDINGS];
		VkDescriptorBufferInfo buffers[GFXVK_BINDINGS];
		for (u32 i = 0; i < shader->bindingCount; i++)
		{
			const u32 binding = shader->bindings[i].binding;
			const VkDescriptorType type = shader->bindings[i].type;
			VkWriteDescriptorSet *write = &writes[i];
			memset(write, 0, sizeof(*write));
			write->sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			write->dstSet = set;
			write->dstBinding = binding;
			write->descriptorCount = 1;
			write->descriptorType = type;
			write->pImageInfo = &images[i];
			write->pBufferInfo = &buffers[i];
			memset(&images[i], 0, sizeof(images[i]));
			if (type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER || type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC)
			{
				buffers[i].buffer = b->constantBuffer[binding];
				buffers[i].offset = b->constantOffset[binding];
				buffers[i].range = b->constantRange[binding];
				if (!buffers[i].buffer)
				{
					buffers[i].buffer = gfxVk.nullBuffer.buffer;
					buffers[i].offset = 0;
					buffers[i].range = gfxVk.nullBuffer.size;
				}
				if (type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC)
					buffers[i].offset = 0;  // BindSet gives it
			}
			else if (type == VK_DESCRIPTOR_TYPE_SAMPLER)
			{
				images[i].sampler = b->samplers[binding - GFXVK_BINDING_SAMPLER];
				if (!images[i].sampler)
					images[i].sampler = gfxVk.nullSampler;
			}
			else if (type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE || type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE)
			{
				const bool sampled = type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
				const GfxVkView *view = sampled ? SampledView(shader, b, &shader->bindings[i])
					: &b->unordered[binding - GFXVK_BINDING_UNORDERED];
				const GfxVkImage *image = view->image;
				if (image && graphics && IsTarget(image, color, colorCount, depth))
					image = nullptr;
				if (image && wideDraw == GFXVK_WIDE_SECOND && image->wide && sampled)
				{
					image = SecondImage(view);
					images[i].imageView = image->view;
					images[i].imageLayout = ReadLayout(image);
				}
				else if (image)
				{
					images[i].imageView = view->imageView ? view->imageView : image->view;
					images[i].imageLayout = sampled ? ReadLayout(image) : VK_IMAGE_LAYOUT_GENERAL;
				}
				else
				{
					const VkImageViewType viewType = shader->bindings[i].viewType;
					const bool depthSlot = binding >= GFXVK_BINDING_DEPTH
						&& shader->depthSamplers >> (binding - GFXVK_BINDING_DEPTH) & 1;
					images[i].imageView = depthSlot ? gfxVk.nullDepth.view
						: viewType == VK_IMAGE_VIEW_TYPE_CUBE ? gfxVk.nullCube.textureView
						: viewType == VK_IMAGE_VIEW_TYPE_3D ? gfxVk.nullVolume.textureView
						: sampled ? gfxVk.nullImage.textureView : gfxVk.nullImage.view;
					images[i].imageLayout = VK_IMAGE_LAYOUT_GENERAL;
				}
			}
			else  // storage buffers: t slots read-only, u slots read-write
			{
				const GfxVkView *view = binding >= GFXVK_BINDING_UNORDERED
					? &b->unordered[binding - GFXVK_BINDING_UNORDERED]
					: &b->resources[binding - GFXVK_BINDING_RESOURCE];
				if (view->buffer)
				{
					buffers[i].buffer = view->buffer->buffer;
					buffers[i].offset = view->offset;
					buffers[i].range = view->range ? view->range : VK_WHOLE_SIZE;
				}
				else
				{
					buffers[i].buffer = gfxVk.nullBuffer.buffer;
					buffers[i].offset = 0;
					buffers[i].range = VK_WHOLE_SIZE;
				}
			}
		}
		vk.UpdateDescriptorSets(gfxVk.device, shader->bindingCount, writes, 0, nullptr);
		b->set = set;
		BindSet(cmd, bindPoint, layout, graphics ? stage : 0, shader, b);
		descriptorSets++;
	}
	return true;
}

// ---- drawing -----------------------------------------------------------------------------------------------
// The depth and stencil state, culling and depth bias: only what differs from what was last given.
void GfxDevice::FlushStates()
{
	const bool all = statesUnknown;
	GfxVkRasterizerState raster = *rasterizer;
	raster.depthBiasClamp = gfxVk.enabled.depthBiasClamp ? raster.depthBiasClamp : 0.0f;
	const GfxVkRasterizerState *was = &givenRaster;
	const bool bias = raster.depthBias != 0.0f || raster.slopeScaledDepthBias != 0.0f;
	if (all || raster.cullMode != was->cullMode)
		vk.CmdSetCullMode(cmd, raster.cullMode);
	// the viewport is flipped (SetViewport), so winding on screen is Direct3D's
	if (all || raster.frontCounterClockwise != was->frontCounterClockwise)
		vk.CmdSetFrontFace(cmd, raster.frontCounterClockwise ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE);
	if (all || bias != (was->depthBias != 0.0f || was->slopeScaledDepthBias != 0.0f))
		vk.CmdSetDepthBiasEnable(cmd, bias);
	if (all || raster.depthBias != was->depthBias || raster.depthBiasClamp != was->depthBiasClamp
		|| raster.slopeScaledDepthBias != was->slopeScaledDepthBias)
		vk.CmdSetDepthBias(cmd, raster.depthBias, raster.depthBiasClamp, raster.slopeScaledDepthBias);
	givenRaster = raster;

	const GfxVkDepthStencilState *now = depthStencil;
	const GfxVkDepthStencilState *given = &givenDepth;
	if (all || now->depthTest != given->depthTest)
		vk.CmdSetDepthTestEnable(cmd, now->depthTest);
	if (all || now->depthWrite != given->depthWrite)
		vk.CmdSetDepthWriteEnable(cmd, now->depthWrite);
	if (all || now->depthCompare != given->depthCompare)
		vk.CmdSetDepthCompareOp(cmd, now->depthCompare);
	if (all || now->stencilTest != given->stencilTest)
		vk.CmdSetStencilTestEnable(cmd, now->stencilTest);
	const VkStencilOpState *const faces[2] = {&now->front, &now->back}, *const old[2] = {&given->front, &given->back};
	for (u32 i = 0; i < 2; i++)
	{
		if (!all && !memcmp(faces[i], old[i], sizeof(VkStencilOpState)))
			continue;
		const VkStencilFaceFlags face = i ? VK_STENCIL_FACE_BACK_BIT : VK_STENCIL_FACE_FRONT_BIT;
		vk.CmdSetStencilOp(cmd, face, faces[i]->failOp, faces[i]->passOp, faces[i]->depthFailOp, faces[i]->compareOp);
		vk.CmdSetStencilCompareMask(cmd, face, faces[i]->compareMask);
		vk.CmdSetStencilWriteMask(cmd, face, faces[i]->writeMask);
	}
	givenDepth = *now;
	statesDirty = statesUnknown = false;
}

bool GfxDevice::FlushDraw()
{
	if (!shaders[GFXVK_VS] || !blend || !depthStencil || !rasterizer)
	{
		GfxVk_SetError("a draw without a vertex shader or its state objects", 0);
		return false;
	}
	if (pipelineDirty)
	{
		GfxVkPipelineKey key;
		memset(&key, 0, sizeof(key));
		GfxVkPipelineParts parts;
		memcpy(parts.shaders, shaders, sizeof(parts.shaders));
		parts.layout = vertexLayout;
		parts.blend = blend;
		key.polygonMode = rasterizer->polygonMode;
		key.depthClip = rasterizer->depthClip;
		key.topologyClass = TopologyClass(topology);
		GfxVkPipeline_SetTargets(&key, colorCount, color, depth, srgbWrite, wideDraw);
		GfxVkPixelVariant variant = pixelVariant;
		variant.depthTextures = depthTextures;
		GfxVkPipeline_FinishKey(&key, &parts, &variant);
		pipeline = GfxVkPipeline_Get(&key, &parts);
		if (!pipeline)
			return false;
		pipelineDirty = false;
	}
	if (imagesDirty)
	{
		if (!PrepareImages(0, GFXVK_GRAPHICS_STAGES))
			return false;
		imagesDirty = false;
	}
	if (!BeginRendering())
		return false;
	if (countsSamples && !segment && GfxVkOcclusion_AnyOpen())
		segment = GfxVkOcclusion_BeginSegment(cmd);
	if (boundPipeline != pipeline->pipeline)
	{
		vk.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline->pipeline);
		boundPipeline = pipeline->pipeline;
		pipelineBinds++;
		if (boundLayout != pipeline->layout)
		{
			// sets bound for another layout do not carry over: every stage binds again (the sets are still right)
			boundLayout = pipeline->layout;
			for (u32 i = 0; i < GFXVK_GRAPHICS_STAGES; i++)
				bindings[i].unbound = true;
		}
	}
	if (viewportDirty)
	{
		vk.CmdSetViewport(cmd, 0, 1, &viewport);
		viewportDirty = false;
	}
	if (scissorDirty)
	{
		vk.CmdSetScissor(cmd, 0, 1, &scissor);
		scissorDirty = false;
	}
	if (stencilDirty)
	{
		vk.CmdSetStencilReference(cmd, VK_STENCIL_FACE_FRONT_AND_BACK, stencilRef);
		stencilDirty = false;
	}
	if (topologyDirty)
	{
		vk.CmdSetPrimitiveTopology(cmd, topology);
		topologyDirty = false;
	}
	if (statesDirty)
		FlushStates();
	if (vertexDirty && vertexLayout && vertexLayout->streamCount)
	{
		VkBuffer streams[GFXVK_VERTEX_STREAMS];
		for (u32 i = 0; i < vertexLayout->streamCount; i++)
			streams[i] = vertexBuffer[i] ? vertexBuffer[i] : gfxVk.nullBuffer.buffer;
		vk.CmdBindVertexBuffers2(cmd, 0, vertexLayout->streamCount, streams, vertexOffset, nullptr, vertexStride);
		vertexDirty = false;
	}
	return BindDescriptors(0, GFXVK_GRAPHICS_STAGES, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline->layout);
}

// Whether the pixel shader reads a target that has a second image; *linear: without the sRGB curve.
bool GfxDevice::WideReads(bool *linear) const
{
	const GfxVkShader *shader = shaders[GFXVK_PS];
	bool reads = false;
	for (u32 i = 0; shader && i < shader->bindingCount; i++)
	{
		if (shader->bindings[i].type != VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE)
			continue;
		const GfxVkView *view = SampledView(shader, &bindings[GFXVK_PS], &shader->bindings[i]);
		if (!view->image || !view->image->wide || IsTarget(view->image, color, colorCount, depth))
			continue;
		reads = true;
		*linear |= view->imageView == view->image->srgbTextureView;
	}
	return reads;
}

// Before a draw: which images it writes. True when it has to be drawn twice, once for each kind of image that it reads.
bool GfxDevice::StartWide()
{
	u32 wanted = GFXVK_WIDE_NONE;
	if (Wide())
	{
		wanted = GFXVK_WIDE_BOTH;
		bool linear = false;
		if (GfxVkWide_DrawsTwice(depthStencil) && WideReads(&linear))
			wanted = GFXVK_WIDE_FIRST;
		GfxVkWide *wide = color[0]->wide;
		wide->linearMade = false;
		if (!gfxVk.wideInterface)
		{
			const VkPipelineColorBlendAttachmentState *target = blend ? &blend->targets[0] : nullptr;
			const VkExtent3D *size = &color[0]->extent;
			if (wanted == GFXVK_WIDE_BOTH)
				wide->settled &= wide->graded;
			else if (target && !target->blendEnable && (target->colorWriteMask & 7) == 7 && viewport.width >= (float)size->width
				&& -viewport.height >= (float)size->height)
				wide->settled = wide->graded = true;  // the whole picture anew, from settled ones
		}
	}
	pipelineDirty |= wideDraw != wanted;
	wideDraw = wanted;
	return wanted == GFXVK_WIDE_FIRST;
}

// Before a draw's second time: everything as for the first, but for the images. `counted`: draws count for queries.
bool GfxDevice::SecondWide(bool counted)
{
	bool linear = false;
	WideReads(&linear);
	for (u32 slot = 0; linear && slot < GFXVK_SAMPLER_SLOTS; slot++)
	{
		const GfxVkView *view = &bindings[GFXVK_PS].resources[slot];
		if (!view->image || !view->image->wide || view->imageView != view->image->srgbTextureView
			|| IsTarget(view->image, color, colorCount, depth))
			continue;
		EndRendering();
		bool recorded;
		if (!GfxVkWide_Linear(cmd, view->image, &recorded))
			return false;
		if (recorded)
			Continue(cmd);
	}
	EndSegment();
	countsSamples = false;
	wideDraw = GFXVK_WIDE_SECOND;
	pipelineDirty = imagesDirty = bindings[GFXVK_PS].dirty = true;
	const bool ready = FlushDraw();
	countsSamples = counted;
	wideDraw = GFXVK_WIDE_NONE;
	pipelineDirty = imagesDirty = bindings[GFXVK_PS].dirty = true;
	return ready;
}

bool GfxDevice::Draw(u32 vertexCount, u32 instanceCount, u32 firstVertex, u32 firstInstance)
{
	const bool twice = StartWide();
	if (!FlushDraw())
		return false;
	vk.CmdDraw(cmd, vertexCount, instanceCount, firstVertex, firstInstance);
	drawCount++;
	if (twice)
	{
		if (!SecondWide(countsSamples))
			return false;
		vk.CmdDraw(cmd, vertexCount, instanceCount, firstVertex, firstInstance);
	}
	return true;
}

bool GfxDevice::DrawIndexed(u32 indexCount, u32 instanceCount, u32 firstIndex, int vertexOffsetValue,
	u32 firstInstance)
{
	const bool twice = StartWide();
	if (!FlushDraw())
		return false;
	if (indexDirty)
	{
		vk.CmdBindIndexBuffer(cmd, indexBuffer, indexOffset, indexType);
		indexDirty = false;
	}
	vk.CmdDrawIndexed(cmd, indexCount, instanceCount, firstIndex, vertexOffsetValue, firstInstance);
	drawCount++;
	if (twice)
	{
		if (!SecondWide(countsSamples))
			return false;
		vk.CmdBindIndexBuffer(cmd, indexBuffer, indexOffset, indexType);
		vk.CmdDrawIndexed(cmd, indexCount, instanceCount, firstIndex, vertexOffsetValue, firstInstance);
	}
	return true;
}

// Compute runs outside the render pass. Direct3D's driver ordered a dispatch against the draws around it; here the
// pass is ended, and the images the shader reads or writes are moved to the layouts it uses them in.
bool GfxDevice::Dispatch(u32 x, u32 y, u32 z)
{
	const GfxVkShader *shader = shaders[GFXVK_CS];
	if (!shader)
	{
		GfxVk_SetError("a dispatch without a compute shader", 0);
		return false;
	}
	EndRendering();
	if (!PrepareImages(GFXVK_CS, 1))
		return false;
	imagesDirty = true;  // what it wrote may be read by the next draw in another layout
	vk.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, shader->computePipeline);
	bindings[GFXVK_CS].dirty = true;
	if (!BindDescriptors(GFXVK_CS, 1, VK_PIPELINE_BIND_POINT_COMPUTE, shader->computeLayout))
		return false;
	vk.CmdDispatch(cmd, x, y, z);
	dispatchCount++;
	return true;
}

void GfxDevice::CopyImageToBuffer(GfxVkImage *image, GfxVkBuffer *buffer)
{
	EndRendering();
	GfxVkImage_Transition(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
	VkBufferImageCopy region = {};
	region.imageSubresource.aspectMask = image->aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? VK_IMAGE_ASPECT_DEPTH_BIT
		: VK_IMAGE_ASPECT_COLOR_BIT;
	region.imageSubresource.layerCount = 1;
	region.imageExtent = image->extent;
	vk.CmdCopyImageToBuffer(cmd, image->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer->buffer, 1, &region);
	// the end of a submission makes what it wrote visible to the GPU only, not to the CPU
	VkMemoryBarrier2 barrier = {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
	barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
	barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
	barrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
	barrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
	VkDependencyInfo dependency = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
	dependency.memoryBarrierCount = 1;
	dependency.pMemoryBarriers = &barrier;
	vk.CmdPipelineBarrier2(cmd, &dependency);
	imagesDirty = true;
}
