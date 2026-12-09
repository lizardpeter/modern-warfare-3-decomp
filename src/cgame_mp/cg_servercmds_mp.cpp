// cgame_mp/cg_servercmds_mp.cpp: the Store build's code, as far as it is reconstructed.
#include "cgame_mp/cg_local_mp.h"
#include "client_mp/client_mp.h"
#include "qcommon/dvar.h"

void Dvar_SetFromStringByName(const char *dvarName, const char *string);

// Store 1400A7640  cgame_mp/cg_servercmds_mp.cpp
// The server's dvars for the clients, all of them at once (from the game state): each name in config strings
// 18.. up to the first empty one is set to its value, unless this machine is the server. No check of which dvar
// (B0031): the Store's CG_ParseSingleCodInfo (1400A86B0), for one that changes later, only sets a dvar flagged for it
// or on its allow-list.
void CG_ParseCodInfo(int localClientNum)
{
	bool demoPlaying = CL_Demo_IsPlaying((LocalClientNum_t)localClientNum);
	if (cgsArray[localClientNum].localServer)
		return;
	for (int i = 0; i < MAX_CODINFO; ++i)
	{
		const char *dvarName = CL_GetConfigString(CS_CODINFO_NAMES + i);
		if (!*dvarName)
			return;
		const char *value = CL_GetConfigString(CS_CODINFO_VALUES + i);
		if (demoPlaying)
			value = CL_Demo_GetAdjustedTimeForCodInfoDvar(dvarName, value);
		Dvar_SetFromStringByName(dvarName, value);
	}
}
