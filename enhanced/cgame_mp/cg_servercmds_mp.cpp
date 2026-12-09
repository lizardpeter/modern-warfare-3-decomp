// enhanced/cgame_mp/cg_servercmds_mp.cpp: the server's dvars checked at connect too (P0037; B0031).
//
// A server mirrors some of its dvars to the clients through the "codinfo" config strings (names 18.., values 218..).
// The Store build checks one that changes later (CG_ParseSingleCodInfo 1400A86B0): it sets it only if the client's
// dvar is flagged for it (bits 0x18) or its name is on the Store's allow-list (sub_140313730, 29 CRC-32s). But
// CG_ParseCodInfo, which sets all of them from the game state at every connect, kept the Xbox reference's
// set-anything: a server could set any client dvar, saved settings included, just by listing it. Here the game state
// path applies the same check as the Store's own update path; everything else is the original's
// (src/cgame_mp/cg_servercmds_mp.cpp).
#include "cgame_mp/cg_local_mp.h"
#include "client_mp/client_mp.h"
#include "qcommon/dvar.h"

void Dvar_SetFromStringByName(const char *dvarName, const char *string);
bool sub_140313730(const char *dvarName);  // the Store's codinfo allow-list

#define DVAR_CODINFO_FLAGS 0x18  // the flag bits CG_ParseSingleCodInfo accepts

// CG_ParseSingleCodInfo's condition (Store 1400A86B0), for both paths.
bool CG_IsCodInfoDvarAllowed(const char *dvarName)
{
	const dvar_t *dvar = Dvar_FindMalleableVar(dvarName);
	if (dvar && (dvar->flags & DVAR_CODINFO_FLAGS))
		return true;
	return sub_140313730(dvarName);
}

// Store 1400A7640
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
		if (CG_IsCodInfoDvarAllowed(dvarName))
			Dvar_SetFromStringByName(dvarName, value);
	}
}
