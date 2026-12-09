// enhanced/cgame_mp/cg_view_hook.cpp: the own view drawn at the render time (P0032; B0027).
//
// Prediction (CG_PredictPlayerState_Internal 1400A1420) runs the user commands to the newest one, which CL_Frame made
// this frame at cl.serverTime: the predicted player is where they are at that whole millisecond. P0032 draws everything
// else at the render time T_r = cl.serverTime + a fraction of a millisecond (+ a slew); without this the own view
// would still move by whole-millisecond frame times while the world around it moves smoothly.
//
// CG_DrawActiveFrame's call to CalcViewValues (140070054) points here (a call hook, tools/runtime_link.py
// CALL_HOOKS). CalcViewValues builds the view from the predicted state: refdef.vieworg, and the two copies of it
// CG_DrawActiveFrame passes on. Nothing in it writes the predicted origin, so carrying the finished view forward by the
// player's velocity over T_r - commandTime is the view at T_r; the predicted state itself, and so the simulation, are
// untouched. Only a fresh prediction is moved: a state interpolated between snapshots (demo playback, following
// another player) is already at T_r through CG_SetFrameInterpolation, and a view taken from a turret or vehicle, or
// any player type other than normal, noclip or ufo, keeps the original's.
#include "cgame_mp/cg_local_mp.h"
#include "client_mp/client_mp.h"
#include "enhanced/render_time.h"

// Store 1406282F0 and its copies: the view's origin moved forward by the player's velocity to the render time.
void CG_StepViewToRenderTime()
{
	cg_s *cgameGlob = &cgArray[0];
	const cg_predictedPlayerState *ps = &cgameGlob->predictedPlayerState;
	clientActive_t *cl = CL_GetLocalClientGlobals(LOCAL_CLIENT_0);
	if (ps->commandTime != cl->serverTime)
		return;  // not this frame's prediction
	if (ps->pm_type != 0 && ps->pm_type != 2 && ps->pm_type != 3)
		return;
	if (ps->linkFlags & 0x203800)
		return;
	double offset = CL_RenderTimeOffset();
	if (offset == 0.0)
		return;
	float seconds = (float)(offset / 1000.0);
	for (int i = 0; i < 3; ++i)
	{
		float step = ps->velocity[i] * seconds;
		cgameGlob->refdef.vieworg[i] += step;
		cgameGlob->viewOrigin[i] += step;
		cgameGlob->viewOriginFinal[i] += step;
	}
}

extern "C" void Enhanced_CalcViewValues(int localClientNum)
{
	CalcViewValues(localClientNum);
	CG_StepViewToRenderTime();
}
