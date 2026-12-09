// cgame_mp/cg_local_mp.h: the client game's globals, at their Store offsets as far as they're known.
//
// cg_s begins with predictedPlayerState, as the reference's does (cgArray[0] at 1405BD0B0); the offsets below are the
// Store build's (its snapshots are larger than the Xbox 360's, so everything after them moves).
#pragma once

struct snapshot_s
{
	char unknown0[0x3314];
	int serverTime;  // CG_SetFrameInterpolation (140092050) reads +0x3314 of both snapshots
};

struct cg_s
{
	char predictedPlayerState[0x3370];  // playerState_s and the fields up to the snapshots
	snapshot_s *snap;
	snapshot_s *nextSnap;
	char unknown3380[0x6B1F8 - 0x3380];
	float frameInterpolation;  // how far cg.time is from snap to nextSnap, 0 and up
	int frametime;
	int time;
	int oldTime;
};
static_assert(__builtin_offsetof(cg_s, snap) == 0x3370, "cg_s::snap (Store 1405C0420)");
static_assert(__builtin_offsetof(cg_s, frameInterpolation) == 0x6B1F8, "cg_s::frameInterpolation (Store 1406282A8)");
static_assert(__builtin_offsetof(cg_s, time) == 0x6B200, "cg_s::time (Store 1406282B0)");

extern cg_s cgArray[1];

bool CL_Demo_GetJumpTimeFlag();
void CG_SetFrameInterpolation(int localClientNum);
