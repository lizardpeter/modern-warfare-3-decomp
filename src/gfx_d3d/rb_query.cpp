// gfx_d3d/rb_query.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_state.h"
#include "gfx_d3d/rb_backend.h"

#include <string.h>

// Store 1401B7720  gfx_d3d/rb_query.cpp:450
// Empties the occlusion query slots, once.
void RB_InitOcclusionQueries()
{
	Sys_EnterCriticalSection(0x26);  // CRITSECT_OCCLUSION_QUERY
	if (!s_occlusionQueriesInited)
	{
		memset(occlusionQueryArray, 0, sizeof(occlusionQueryArray));
		for (int i = 0; i < 16; ++i)
			occlusionQueryArray[i].localClientNum = -1;
		s_occlusionQueriesInited = true;
	}
	Sys_LeaveCriticalSection(0x26);
}

// Store 1401B71C0  gfx_d3d/rb_query.cpp:547
// Takes the first free slot for a client's query (at a position, when it has one) and returns its index; 0xFFFF with
// a warning when all 16 are taken.
unsigned short RB_AllocOcclusionQuery(int localClientNum, const float *position, bool arg2, float depthBias)
{
	Sys_EnterCriticalSection(0x26);
	for (unsigned short i = 0; i < 16; ++i)
	{
		OcclusionQuery *query = &occlusionQueryArray[i];
		if (query->enabled)
			continue;
		query->enabled = true;
		query->error = false;
		query->unknown2 = arg2;
		query->isValidPos = position != nullptr;
		if (position)
		{
			query->position[0] = position[0];
			query->position[1] = position[1];
			query->position[2] = position[2];
		}
		query->hitNum = 0;
		query->lastVisibility = 0.0f;
		query->depthBias = depthBias;
		query->localClientNum = localClientNum;
		query->issued[0] = false;
		query->issued[1] = false;
		Sys_LeaveCriticalSection(0x26);
		return i;
	}
	Sys_LeaveCriticalSection(0x26);
	R_WarnOncePerFrame(0x3F, 16);  // R_WARN_MAX_OCCLUSION_QUERIES
	return 0xFFFF;
}

// Store 1401B84E0  gfx_d3d/rb_sky.cpp:279
void RB_AllocSunSpriteQueries()
{
	for (unsigned int i = 0; i < data_14442F468; ++i)
		data_144190968[i].occlusionQuery = RB_AllocOcclusionQuery(i, nullptr, false, 0.0f);
}

// Store 1401B7430  gfx_d3d/rb_query.cpp (reference: RB_DrawOcclusionQueries)
// Draws a view's occlusion queries that have a position, each a 16 x 16 pixel square inside the query of the frame's
// parity (two queries take turns), and takes the result that query has from two frames ago: the share of the samples
// a wholly visible square has (RB_CalcSunSpriteSamples). A result that isn't in or failed leaves the last one. Without a
// query from the device, sub_1401B7E50 traces instead.
void RB_DrawOcclusionQueries(int localClientNum)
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
					long hr = query->query[parity]->lpVtbl->GetData(query->query[parity], &samples, sizeof(samples), 1);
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
				query->query[parity]->lpVtbl->Issue(query->query[parity], 2);  // D3DISSUE_BEGIN
				RB_EndTessSurface();
				query->query[parity]->lpVtbl->Issue(query->query[parity], 1);  // D3DISSUE_END
				query->issued[parity] = true;
			}
		}
		if (data_14418F0CC)
			RB_EndTessSurface();
	}
}

// Store 1401B7620  gfx_d3d (PC)
// Releases what sub_1401B7110 made.
void RB_FreeOcclusionQueries()
{
	Sys_EnterCriticalSection(0x26);
	for (int i = 0; i < 16; ++i)
	{
		for (int j = 0; j < 2; ++j)
		{
			if (occlusionQueryArray[i].query[j])
				R_ReleaseAndClear(occlusionQueryArray[i].query[j]);
		}
	}
	Sys_LeaveCriticalSection(0x26);
}

// 827A9AE0  gfx_d3d/rb_query.cpp:598  Store 1401B76C0
void RB_FreeOcclusionQuery(unsigned short handle)
{
	Sys_EnterCriticalSection(0x26);
	occlusionQueryArray[handle].enabled = false;
	Sys_LeaveCriticalSection(0x26);
}

// 827A9D28  gfx_d3d/rb_query.cpp:643  Store 1401B7A70
void RB_SetOcclusionQueryPosition(unsigned short handle, const float *position)
{
	OcclusionQuery *query = &occlusionQueryArray[handle];
	query->position[0] = position[0];
	query->position[1] = position[1];
	query->position[2] = position[2];
	query->isValidPos = true;
}

// 827A9DD0  gfx_d3d/rb_query.cpp:664  Store 1401B7700
float RB_GetOcclusionQueryVisibility(unsigned short handle)
{
	return occlusionQueryArray[handle].lastVisibility;
}

// Store 1401B8A40  gfx_d3d/rb_sky.cpp
void RB_FreeSunSpriteQueries()
{
	for (unsigned int i = 0; i < data_14442F468; ++i)
	{
		RB_FreeOcclusionQuery(data_144190968[i].occlusionQuery);
		data_144190968[i].occlusionQuery = 0xFFFF;
	}
}
