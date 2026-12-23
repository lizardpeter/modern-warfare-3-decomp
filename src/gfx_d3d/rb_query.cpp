// gfx_d3d/rb_query.cpp: the Store build's code, as far as it is reconstructed.
#include "gfx_d3d/r_state.h"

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
