// Occlusion queries (vk_device.h): Direct3D 9's, which count samples from one point in the commands to another, on Vulkan's,
// which live inside one render pass.

#include <string.h>

#include "vk_device.h"

static GfxVkOcclusion *s_queries;  // those that hold segments or are open
static u32 s_open;

bool GfxVkOcclusion_AnyOpen()
{
	return s_open != 0;
}

bool GfxVkOcclusion_CreatePool(GfxVkFrame *frame)
{
	VkQueryPoolCreateInfo info = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
	info.queryType = VK_QUERY_TYPE_OCCLUSION;
	info.queryCount = GFXVK_OCCLUSION_SEGMENTS;
	const VkResult result = vk.CreateQueryPool(gfxVk.device, &info, nullptr, &frame->occlusion);
	if (result != VK_SUCCESS)
	{
		GfxVk_SetError("vkCreateQueryPool", result);
		return false;
	}
	frame->occlusionUsed = GFXVK_OCCLUSION_SEGMENTS;  // new queries have to be reset before their first use, as used ones do
	return true;
}

// Takes a slot's segments into the sum. The GPU is done with them.
static void Collect(GfxVkOcclusion *query, u32 slot)
{
	while (query->count[slot])
	{
		u64 samples[64];
		const u32 count = query->count[slot] < 64 ? query->count[slot] : 64;
		const VkResult result = vk.GetQueryPoolResults(gfxVk.device, gfxVk.frames[slot].occlusion, query->first[slot], count,
			sizeof(samples), samples, sizeof(samples[0]), VK_QUERY_RESULT_64_BIT);
		if (result != VK_SUCCESS)
		{
			GfxVk_SetError("vkGetQueryPoolResults", result);
			query->count[slot] = 0;
			return;
		}
		for (u32 i = 0; i < count; i++)
			query->samples += samples[i];
		query->first[slot] += count;
		query->count[slot] -= count;
	}
}

static void Unlink(GfxVkOcclusion *query)
{
	if (query->open)
		s_open--;
	for (GfxVkOcclusion **link = &s_queries; *link; link = &(*link)->next)
	{
		if (*link == query)
		{
			*link = query->next;
			break;
		}
	}
	query->linked = query->open = false;
}

void GfxVkOcclusion_Open(GfxVkOcclusion *query)
{
	// begun again: what it counted before doesn't matter any more
	if (query->linked)
		Unlink(query);
	memset(query, 0, sizeof(*query));
	query->first[gfxVk.frame] = gfxVk.frames[gfxVk.frame].occlusionUsed;
	query->linked = query->open = true;
	query->next = s_queries;
	s_queries = query;
	s_open++;
}

void GfxVkOcclusion_Close(GfxVkOcclusion *query)
{
	if (!query->open)
		return;
	query->open = false;
	s_open--;
	query->count[gfxVk.frame] = gfxVk.frames[gfxVk.frame].occlusionUsed - query->first[gfxVk.frame];
	query->position = GfxVk_Position();
}

void GfxVkOcclusion_Destroy(GfxVkOcclusion *query)
{
	if (query->linked)
		Unlink(query);
}

u64 GfxVkOcclusion_Samples(GfxVkOcclusion *query)
{
	for (u32 slot = 0; slot < GFXVK_FRAMES; slot++)
		Collect(query, slot);
	return query->samples;
}

bool GfxVkOcclusion_BeginSegment(VkCommandBuffer cmd)
{
	GfxVkFrame *frame = &gfxVk.frames[gfxVk.frame];
	if (frame->occlusionUsed == GFXVK_OCCLUSION_SEGMENTS)
	{
		GfxVk_SetError("the frame's occlusion queries are used up", 0);
		return false;
	}
	vk.CmdBeginQuery(cmd, frame->occlusion, frame->occlusionUsed++,
		gfxVk.enabled.occlusionQueryPrecise ? (VkQueryControlFlags)VK_QUERY_CONTROL_PRECISE_BIT : 0);
	return true;
}

void GfxVkOcclusion_EndSegment(VkCommandBuffer cmd)
{
	GfxVkFrame *frame = &gfxVk.frames[gfxVk.frame];
	vk.CmdEndQuery(cmd, frame->occlusion, frame->occlusionUsed - 1);
}

void GfxVkOcclusion_BeginFrame(u32 slot, VkCommandBuffer cmd)
{
	GfxVkFrame *frame = &gfxVk.frames[slot];
	// results nobody has asked for yet are in the pool this frame is about to use
	for (GfxVkOcclusion *query = s_queries; query; query = query->next)
	{
		Collect(query, slot);
		query->first[slot] = 0;
	}
	if (frame->occlusionUsed)
		vk.CmdResetQueryPool(cmd, frame->occlusion, 0, frame->occlusionUsed);
	frame->occlusionUsed = 0;
}

void GfxVkOcclusion_EndFrame(u32 slot)
{
	for (GfxVkOcclusion *query = s_queries; query; query = query->next)
		if (query->open)
			query->count[slot] = gfxVk.frames[slot].occlusionUsed - query->first[slot];
}

void GfxVkOcclusion_Shutdown()
{
	for (u32 i = 0; i < GFXVK_FRAMES; i++)
		vk.DestroyQueryPool(gfxVk.device, gfxVk.frames[i].occlusion, nullptr);
	while (s_queries)
		Unlink(s_queries);
}
