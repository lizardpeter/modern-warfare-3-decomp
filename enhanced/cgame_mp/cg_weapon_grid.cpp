// enhanced/cgame_mp/cg_weapon_grid.cpp: the viewmodel's movement on a fixed 5 ms grid (P0040; B0034).
//
// CG_AddViewWeapon (140078CB0) builds a weaponState_t from cg (the inlined CG_BuildWeaponState), steps it with
// BG_CalculateWeaponMovement (140050340: base position, sway, recoil, bob) by the frame's length, and copies it back
// (the inlined CG_SaveWeaponState). The recoil spring is stepped in pieces of at most 5 ms but the pieces are whatever
// is left of the frame (3 ms each at 333 fps; 5, 5, 5 and 1.67 at 60), and the sway and base position lerp by the
// frame's length: how the gun kicks and settles depends on the frame rate.
//
// Its call at 140078F75 points here (a call hook). The carried state is stepped in exact 5 ms steps, one for each
// multiple of 5 ms of game time passed up to the render time (P0032), with each step's time; the gun is then drawn
// from a copy stepped the rest of the way to the render time. The state CG_SaveWeaponState keeps is the grid's, so the
// spring sees the same 5 ms steps at every frame rate. A jump of over a second (a new map, a long pause) starts the
// grid again from the render time; a stall steps at most 40 times (200 ms) and skips the rest.
#include "cgame_mp/cg_local_mp.h"
#include "enhanced/render_time.h"

// The x64 weaponState_t (the reference's, with an 8-byte ps): the fields the grid sets for each step.
struct weaponState_t
{
	const void *ps;
	float xyspeed;
	float frametime;  // seconds
	float fLastIdleFactor;
	int time;
	char rest[0x90 - 0x18];
};
static_assert(sizeof(weaponState_t) == 0x90, "weaponState_t");
static_assert(__builtin_offsetof(weaponState_t, frametime) == 0xC, "weaponState_t::frametime");

void BG_CalculateWeaponMovement(weaponState_t *ws, float *origin, float *angles);

#define WEAPON_TICK_MSEC 5
#define WEAPON_MAX_TICKS_A_FRAME 40

struct WeaponMovementGrid
{
	bool valid;
	int lastTick;  // the game time (cg.time's clock, ms) the carried state is at
};
static WeaponMovementGrid s_weaponGrid;

static int WeaponTickFloor(double time)
{
	long long t = (long long)time;
	if ((double)t > time)
		--t;
	long long r = t % WEAPON_TICK_MSEC;
	if (r < 0)
		r += WEAPON_TICK_MSEC;
	return (int)(t - r);
}

extern "C" void Enhanced_CalculateWeaponMovement(weaponState_t *ws, float *origin, float *angles)
{
	const cg_s *cgameGlob = &cgArray[0];
	double renderTime = (double)cgameGlob->time + CL_RenderTimeOffset();
	int baseTime = ws->time;  // ws->time at cg.time; each step's is moved by the step's distance from cg.time
	if (!s_weaponGrid.valid || renderTime < s_weaponGrid.lastTick - 1000.0 || renderTime > s_weaponGrid.lastTick + 1000.0)
	{
		s_weaponGrid.valid = true;
		s_weaponGrid.lastTick = WeaponTickFloor(renderTime);
	}
	int last = WeaponTickFloor(renderTime);
	if ((last - s_weaponGrid.lastTick) / WEAPON_TICK_MSEC > WEAPON_MAX_TICKS_A_FRAME)
		s_weaponGrid.lastTick = last - WEAPON_MAX_TICKS_A_FRAME * WEAPON_TICK_MSEC;

	float scratchOrigin[3], scratchAngles[3];
	while (s_weaponGrid.lastTick + WEAPON_TICK_MSEC <= last)
	{
		s_weaponGrid.lastTick += WEAPON_TICK_MSEC;
		ws->frametime = 0.005f;  // exactly the recoil's own 5 ms piece (5 * 0.001f rounds just above it)
		ws->time = baseTime - (cgameGlob->time - s_weaponGrid.lastTick);
		BG_CalculateWeaponMovement(ws, scratchOrigin, scratchAngles);
	}

	weaponState_t presented = *ws;
	double rest = renderTime - s_weaponGrid.lastTick;
	presented.frametime = rest > 0.0 ? (float)(rest * 0.001) : 0.0f;
	presented.time = baseTime;
	BG_CalculateWeaponMovement(&presented, origin, angles);
	ws->time = baseTime;
}
