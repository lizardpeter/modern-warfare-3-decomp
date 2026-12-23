// Direct3D 9's queries (engine.h).

#include <string.h>

#include "engine.h"
#include "vk_platform.h"

enum : u32
{
	QUERY_EVENT = 8,       // D3DQUERYTYPE
	QUERY_OCCLUSION = 9,
};

struct VkQuery
{
	u32 type;
	volatile bool issued;          // an end: otherwise it was never issued, or is counting
	volatile u64 position;         // an event's point in the GPU's work
	GfxVkOcclusion occlusion;
};

VkQuery *VkQuery_Create(u32 d3dQueryType)
{
	if (d3dQueryType != QUERY_EVENT && d3dQueryType != QUERY_OCCLUSION)
		return nullptr;
	VkQuery *query = (VkQuery *)GfxVkPlatform_Alloc(sizeof(VkQuery));
	if (query)
		query->type = d3dQueryType;
	return query;
}

void VkQuery_Issue(VkQuery *query, u32 flags)
{
	if (query->type == QUERY_EVENT)
	{
		// All that was recorded, in this frame or before. After a present nothing is, and the event needs no frame of its own.
		__atomic_store_n(&query->position, GfxVk_Position(), __ATOMIC_RELAXED);
		__atomic_store_n(&query->issued, true, __ATOMIC_RELEASE);
		return;
	}
	GfxDevice *device = VkRecording();
	if (!device)
		return;
	if (flags & 2)
	{
		query->issued = false;
		device->OpenOcclusion(&query->occlusion);
	}
	else if (query->occlusion.open)
	{
		device->CloseOcclusion(&query->occlusion);
		query->position = query->occlusion.position;
		query->issued = true;
	}
}

long VkQuery_GetData(VkQuery *query, void *data, u32 size, u32 flags)
{
	if (query->type == QUERY_OCCLUSION && query->occlusion.open)
		return 1;
	u32 value = query->type == QUERY_EVENT;
	if (__atomic_load_n(&query->issued, __ATOMIC_ACQUIRE))
	{
		const u64 position = __atomic_load_n(&query->position, __ATOMIC_RELAXED);
		if (flags & 1 && VkFrame_Holds(position))
			VkFrame_Flush();
		if (!GfxVk_Reached(position))
			return 1;
		if (query->type == QUERY_OCCLUSION)
			value = (u32)GfxVkOcclusion_Samples(&query->occlusion);
	}
	if (data)
		memcpy(data, &value, size < sizeof(value) ? size : sizeof(value));
	return 0;
}

void VkQuery_Release(VkQuery *query)
{
	if (query->occlusion.open && VkRecording())
		VkRecording()->CloseOcclusion(&query->occlusion);  // ends the stretch being counted, in its render pass
	GfxVkOcclusion_Destroy(&query->occlusion);
	GfxVkPlatform_Free(query);
}
