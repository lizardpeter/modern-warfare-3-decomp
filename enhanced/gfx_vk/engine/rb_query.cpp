// Vulkan's versions of the functions around the occlusion queries (engine.h): gfx_d3d/rb_sky.cpp's, and r_state.cpp's
// sub_1401B7110. gfx_d3d/rb_query.cpp only keeps the slots and calls nothing of Direct3D's.
#include <windows.h>

#include <string.h>

#include "engine.h"
#include "gfx_d3d/rb_backend.h"

// For RB_CalcSunSpriteSamples (Store 1401B72B0).
extern "C" unsigned int Vk_RB_CalcSunSpriteSamples()
{
	VkQuery *query = VkQueryOf(occlusionQueryArray[0].query[0]);
	if (!query)
		return 0;
	if (data_14418F0CC)
		RB_EndTessSurface();
	R_ClearScreen(gfxCmdBufState.prim.device, 2, colorWhite, 1.0f, 0, nullptr);  // D3DCLEAR_ZBUFFER
	++gfxCmdBufSourceState.constVersions[0x2A];
	memcpy(gfxCmdBufSourceState.consts[0x2A], colorWhite, sizeof(gfxCmdBufSourceState.consts[0x2A]));
	VkQuery_Issue(query, 2);  // D3DISSUE_BEGIN
	R_Set2D(&gfxCmdBufSourceState);
	RB_DrawStretchPic(data_144431AE8, 0.0f, 0.0f, 16.0f, 16.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFF, 9);
	RB_EndTessSurface();
	VkQuery_Issue(query, 1);  // D3DISSUE_END
	unsigned int samples;
	while (VkQuery_GetData(query, &samples, sizeof(samples), 1) == 1)  // D3DGETDATA_FLUSH; S_FALSE
		Sleep(1);
	return samples;
}

// For sub_1401B7110: the 16 pairs of occlusion queries, none issued.
extern "C" void Vk_sub_1401B7110()
{
	Sys_EnterCriticalSection(0x26);
	for (OcclusionQuery &pair : occlusionQueryArray)
	{
		for (int i = 0; i < 2; ++i)
		{
			pair.query[i] = (IDirect3DQuery9 *)VkQuery_Create(9);  // D3DQUERYTYPE_OCCLUSION
			pair.issued[i] = false;
		}
	}
	Sys_LeaveCriticalSection(0x26);
}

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
