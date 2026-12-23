// Vulkan's versions of gfx_d3d/rb_query.cpp's functions that draw and release the occlusion queries (engine.h).
#include <windows.h>

#include "engine.h"
#include "gfx_d3d/rb_backend.h"

// For RB_DrawOcclusionQueries (Store 1401B7430), which says what it does.
extern "C" void Vk_RB_DrawOcclusionQueries(int localClientNum)
{
	RB_SetIdentity();
	for (OcclusionQuery *query = occlusionQueryArray; query < occlusionQueryArray + 16; ++query)
	{
		if (!query->enabled || query->localClientNum != localClientNum)
			continue;
		if (query->isValidPos)
		{
			int parity = data_14442F454 % 2;
			if (!query->query[parity])
			{
				sub_1401B7E50(query);
			}
			else
			{
				RB_SetTessTechnique(data_144431AE8, 4, 6);  // TECHNIQUE_UNLIT
				RB_SetIdentity();
				RB_TessRectBillboard(query->position, query->unknown2, 16.0f, 16.0f, 0xFF000000, query->depthBias);
				float visibility = 0.0f;
				if (query->issued[parity])
				{
					unsigned int samples;
					long hr = VkQuery_GetData(VkQueryOf(query->query[parity]), &samples, sizeof(samples), 1);
					if (hr == 1 || hr < 0)  // S_FALSE: not in yet
						samples = 0xFFFFFFFF;
					if (samples == 0xFFFFFFFF)
						query->error = true;
					unsigned int maxSamples = dx.sunSpriteSamples;
					if (samples > maxSamples)
					{
						query->error = true;
						R_WarnOncePerFrame(0x3E, samples, maxSamples);
					}
					visibility = (float)(long long)samples / (float)(long long)maxSamples;
					if (!(visibility <= 1.0f))
						visibility = 1.0f;
				}
				if (!query->error)
					query->lastVisibility = visibility;
				query->error = false;
				VkQuery_Issue(VkQueryOf(query->query[parity]), 2);  // D3DISSUE_BEGIN
				RB_EndTessSurface();
				VkQuery_Issue(VkQueryOf(query->query[parity]), 1);  // D3DISSUE_END
				query->issued[parity] = true;
			}
		}
		if (data_14418F0CC)
			RB_EndTessSurface();
	}
}

// For RB_FreeOcclusionQueries (Store 1401B7620).
extern "C" void Vk_RB_FreeOcclusionQueries()
{
	Sys_EnterCriticalSection(0x26);
	for (int i = 0; i < 16; ++i)
	{
		for (int j = 0; j < 2; ++j)
		{
			if (occlusionQueryArray[i].query[j])
				VkQuery_Release(VkQueryOf(occlusionQueryArray[i].query[j]));
			occlusionQueryArray[i].query[j] = nullptr;
		}
	}
	Sys_LeaveCriticalSection(0x26);
}
