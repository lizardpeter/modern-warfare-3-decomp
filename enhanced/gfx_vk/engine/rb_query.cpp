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
