// Where a map's loading tells the Vulkan renderer what it needs to know (P0041, vk_pipelines.h). Call hooks
// (tools/runtime_link.py CALL_HOOKS); with Direct3D each only makes the call it stands for.
#include "vk_pipelines.h"
#include "client_mp/client_mp.h"

void Material_OverrideTechniqueSets();
void CL_FirstSnapshot(int localClientNum);
extern bool data_1444361C1;  // the technique sets have to be remapped: zones were loaded, or a detail setting changed

// DB_PostLoadXZone's call and R_BeginFrame's. A material is drawn with the technique set its own is remapped to, so only
// now is it known what it can be drawn with. The function does nothing most times, and then neither does this.
extern "C" void Enhanced_OverrideTechniqueSets()
{
	const bool loaded = data_1444361C1;
	Material_OverrideTechniqueSets();
	if (loaded && !data_1444361C1)
		VkPipelines_ZoneLoaded();
}

// CL_SetCGameTime's call for the first snapshot after a map has loaded: it makes the client active, which ends the loading
// screen. CL_FirstSnapshot itself returns without doing so for a snapshot that isn't active yet, and is called again with
// the next one. So a snapshot can be let go by while pipelines are still being made: frames, network and sound go on as
// they do while the client waits for the server.
extern "C" void Enhanced_FirstSnapshot(int localClientNum)
{
	if (CL_Demo_IsPlaying((LocalClientNum_t)localClientNum) || !VkPipelines_HoldLoading())  // a demo has no snapshots to spare
		CL_FirstSnapshot(localClientNum);
}
