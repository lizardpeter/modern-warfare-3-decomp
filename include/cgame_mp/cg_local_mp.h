// cgame_mp/cg_local_mp.h: the client game's globals, at their Store offsets as far as they're known.
//
// cg_s begins with predictedPlayerState, as the reference's does (cgArray[0] at 1405BD0B0); the offsets below are the
// Store build's (its snapshots are larger than the Xbox 360's, so everything after them moves).
#pragma once

#include "client_mp/client_mp.h"

// cg.refdef (1406282D8): the view the frame is drawn from.
struct cg_refdef
{
	int x, y, width, height;
	float tanHalfFovX, tanHalfFovY;
	float vieworg[3];
	float viewaxis[3][3];
};

struct cg_s
{
	playerState_s predictedPlayerState;
	char unknown330C[0x335C - 0x330C];
	int hiResShotMode;
	char unknown3360[0x3370 - 0x3360];
	snapshot_s *snap;
	snapshot_s *nextSnap;
	char unknown3380[0x6B1F8 - 0x3380];
	float frameInterpolation;  // how far cg.time is from snap to nextSnap, 0 and up
	int frametime;
	int time;
	int oldTime;
	char unknown6B208[0x6B214 - 0x6B208];
	int renderingThirdPerson;
	char unknown6B218[0x6B228 - 0x6B218];
	cg_refdef refdef;
	char unknown6B270[0x70150 - 0x6B270];
	// CalcViewValues leaves refdef.vieworg in both; CG_DrawActiveFrame hands them with the view angles to 14001DFA0
	float viewOrigin[3];
	float viewOriginFinal[3];
	char unknown70168[0x79D68 - 0x70168];
	float compassMapWorldSize[2];
	char unknown79D70[0x79DE0 - 0x79D70];
	float selectedLocation[2];
	float selectedLocationAngle;
	float selectedLocationPrev[2];
	char unknown79DF4[0x79E18 - 0x79DF4];
	int inKillCam;
};
static_assert(__builtin_offsetof(cg_s, predictedPlayerState.locationSelectionInfo) == 0x208, "locationSelectionInfo");
static_assert(__builtin_offsetof(cg_s, compassMapWorldSize) == 0x79D68, "cg_s::compassMapWorldSize");
static_assert(__builtin_offsetof(cg_s, selectedLocation) == 0x79DE0, "cg_s::selectedLocation");
static_assert(__builtin_offsetof(cg_s, hiResShotMode) == 0x335C, "hiResShotMode (Store 1405C040C)");
static_assert(__builtin_offsetof(cg_s, inKillCam) == 0x79E18, "cg_s::inKillCam (Store 140636EC8)");
static_assert(__builtin_offsetof(cg_s, snap) == 0x3370, "cg_s::snap (Store 1405C0420)");
static_assert(__builtin_offsetof(cg_s, frameInterpolation) == 0x6B1F8, "cg_s::frameInterpolation (Store 1406282A8)");
static_assert(__builtin_offsetof(cg_s, time) == 0x6B200, "cg_s::time (Store 1406282B0)");
static_assert(__builtin_offsetof(cg_s, refdef.vieworg) == 0x6B240, "cg_s::refdef.vieworg (Store 1406282F0)");
static_assert(__builtin_offsetof(cg_s, refdef.viewaxis) == 0x6B24C, "cg_s::refdef.viewaxis (Store 1406282FC)");
static_assert(__builtin_offsetof(cg_s, viewOrigin) == 0x70150, "cg_s::viewOrigin (Store 14062D200)");
static_assert(__builtin_offsetof(cg_s, viewOriginFinal) == 0x7015C, "cg_s::viewOriginFinal (Store 14062D20C)");
static_assert(__builtin_offsetof(cg_s, predictedPlayerState.velocity) == 0x28, "playerState_s::velocity");
static_assert(__builtin_offsetof(cg_s, predictedPlayerState.linkFlags) == 0xF8, "playerState_s at Store 1405BD1A8");
static_assert(__builtin_offsetof(cg_s, predictedPlayerState.delta_angles) == 0x60, "playerState_s::delta_angles");
static_assert(__builtin_offsetof(cg_s, predictedPlayerState.viewangles) == 0x158, "playerState_s at Store 1405BD208");
static_assert(__builtin_offsetof(cg_s, renderingThirdPerson) == 0x6B214, "cg_s::renderingThirdPerson (Store 1406282C4)");

extern cg_s cgArray[1];

bool CL_Demo_GetJumpTimeFlag();
void CG_SetFrameInterpolation(int localClientNum);
void CalcViewValues(int localClientNum);

// cgs_t, the client game's static globals (cgsArray[0] at 1406D5D80): the fields the reconstruction reads, at the
// reference's offsets (no pointers before them).
struct cgs_t
{
	int viewX, viewY, viewWidth, viewHeight;
	float viewAspect;
	float viewMult;
	int serverCommandSequence;
	int processedSnapshotNum;
	int localServer;  // this machine is the server (CG_ParseCodInfo skips the server's dvars then)
};
static_assert(__builtin_offsetof(cgs_t, localServer) == 0x20, "cgs_t::localServer");
extern cgs_t cgsArray[1];

// The server's dvars for the clients ("codinfo"): names in config strings 18..217, values in 218..417.
#define CS_CODINFO_NAMES 18
#define CS_CODINFO_VALUES 218
#define MAX_CODINFO 200
const char *CL_GetConfigString(int configStringIndex);
const char *CL_Demo_GetAdjustedTimeForCodInfoDvar(const char *dvarName, const char *value);
void CG_ParseCodInfo(int localClientNum);

