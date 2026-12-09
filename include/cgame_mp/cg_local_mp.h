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

// The start of predictedPlayerState: the playerState_s fields the reconstruction reads (CG_PredictPlayerState_Internal
// 1400A1420 runs the user commands from commandTime; CG_InterpolatePlayerState 1400A1D40 blends origin at +0x1C and
// velocity at +0x28 between the snapshots' states).
struct cg_predictedPlayerState
{
	int commandTime;  // the newest user command's serverTime once predicted
	int pm_type;      // 0 normal, 1 normal linked, 2 noclip, 3 ufo; 6 intermission (CalcViewValues 140074E60)
	char unknown8[0x1C - 0x8];
	float origin[3];
	float velocity[3];  // units per second
	char unknown34[0xF8 - 0x34];
	int linkFlags;  // 0x203800: the view rides a turret or vehicle (CalcViewValues takes it from there)
	char unknownFC[0x3370 - 0xFC];
};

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
	cg_predictedPlayerState predictedPlayerState;  // and the fields up to the snapshots
	snapshot_s *snap;
	snapshot_s *nextSnap;
	char unknown3380[0x6B1F8 - 0x3380];
	float frameInterpolation;  // how far cg.time is from snap to nextSnap, 0 and up
	int frametime;
	int time;
	int oldTime;
	char unknown6B208[0x6B228 - 0x6B208];
	cg_refdef refdef;
	char unknown6B270[0x70150 - 0x6B270];
	// CalcViewValues leaves refdef.vieworg in both; CG_DrawActiveFrame hands them with the view angles to 14001DFA0
	float viewOrigin[3];
	float viewOriginFinal[3];
};
static_assert(__builtin_offsetof(cg_s, snap) == 0x3370, "cg_s::snap (Store 1405C0420)");
static_assert(__builtin_offsetof(cg_s, frameInterpolation) == 0x6B1F8, "cg_s::frameInterpolation (Store 1406282A8)");
static_assert(__builtin_offsetof(cg_s, time) == 0x6B200, "cg_s::time (Store 1406282B0)");
static_assert(__builtin_offsetof(cg_s, refdef.vieworg) == 0x6B240, "cg_s::refdef.vieworg (Store 1406282F0)");
static_assert(__builtin_offsetof(cg_s, refdef.viewaxis) == 0x6B24C, "cg_s::refdef.viewaxis (Store 1406282FC)");
static_assert(__builtin_offsetof(cg_s, viewOrigin) == 0x70150, "cg_s::viewOrigin (Store 14062D200)");
static_assert(__builtin_offsetof(cg_s, viewOriginFinal) == 0x7015C, "cg_s::viewOriginFinal (Store 14062D20C)");
static_assert(__builtin_offsetof(cg_s, predictedPlayerState.velocity) == 0x28, "playerState_s::velocity");
static_assert(__builtin_offsetof(cg_s, predictedPlayerState.linkFlags) == 0xF8, "playerState_s at Store 1405BD1A8");

extern cg_s cgArray[1];

bool CL_Demo_GetJumpTimeFlag();
void CG_SetFrameInterpolation(int localClientNum);
void CalcViewValues(int localClientNum);
