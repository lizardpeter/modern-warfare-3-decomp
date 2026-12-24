// enhanced/cgame_mp/cg_view_hook.cpp: the own view drawn at the render time (P0032; B0027).
//
// Prediction (CG_PredictPlayerState_Internal 1400A1420) runs the user commands to the newest one: the predicted player
// is where they are at that command's time, which P0033's fixed ticks put up to 5 ms before cl.serverTime (the
// original's one command a frame put it at cl.serverTime). P0032 draws everything else at the render time
// T_r = cl.serverTime + a fraction of a millisecond (+ a slew); without this the own view would move in ticks while
// the world around it moves smoothly.
//
// CG_DrawActiveFrame's call to CalcViewValues (140070054) points here (a call hook, tools/runtime_link.py
// CALL_HOOKS). CalcViewValues builds the view from the predicted state: refdef.vieworg, and the two copies of it
// CG_DrawActiveFrame passes on. Nothing in it writes the predicted origin, so carrying the finished view forward by the
// player's velocity over T_r - commandTime (at most a tick and a frame) is the view at T_r; the predicted state itself, and so the simulation, are
// untouched. Only a fresh prediction is moved: a state interpolated between snapshots (demo playback, following
// another player) is already at T_r through CG_SetFrameInterpolation, and a view taken from a turret or vehicle, or
// any player type other than normal, noclip or ufo, keeps the original's.
#include "cgame_mp/cg_local_mp.h"
#include "client_mp/client_mp.h"
#include "enhanced/camera_latch.h"
#include "enhanced/render_time.h"

// Store 1406282F0 and its copies: the view's origin moved forward by the player's velocity to the render time.
void CG_StepViewToRenderTime()
{
	cg_s *cgameGlob = &cgArray[0];
	const cg_predictedPlayerState *ps = &cgameGlob->predictedPlayerState;
	clientActive_t *cl = CL_GetLocalClientGlobals(LOCAL_CLIENT_0);
	if (ps->commandTime != cl->cmds[cl->cmdNumber & 0x7F].serverTime)
		return;  // not a prediction to the newest command
	if (ps->pm_type != 0 && ps->pm_type != 2 && ps->pm_type != 3)
		return;
	if (ps->linkFlags & 0x203800)
		return;
	double ahead = CL_RenderTimeOffset() + (double)(cl->serverTime - ps->commandTime);
	if (ahead == 0.0 || ahead < -20.0 || ahead > 50.0)
		return;  // nothing to move, or not a frame's worth: leave it
	float seconds = (float)(ahead / 1000.0);
	for (int i = 0; i < 3; ++i)
	{
		float step = ps->velocity[i] * seconds;
		cgameGlob->refdef.vieworg[i] += step;
		cgameGlob->viewOrigin[i] += step;
		cgameGlob->viewOriginFinal[i] += step;
	}
}

// The predicted state's view angles are the newest command's, which P0033 makes at 5 ms ticks: above 200 frames a second the
// view would turn only with every other frame, by up to 5 ms old mouse movement (B0062). The view is made from the angles
// the frame's own mouse movement gives; the predicted state gets its own back, as nothing but the view is to change.
extern "C" void Enhanced_CalcViewValues(int localClientNum)
{
	float *viewangles = cgArray[0].predictedPlayerState.viewangles;
	const float pitch = viewangles[0], yaw = viewangles[1];
	float newest[2];
	const bool turned = CameraLatch_NewestAngles(newest);
	if (turned)
	{
		viewangles[0] = newest[0];
		viewangles[1] = newest[1];
	}
	CalcViewValues(localClientNum);
	if (turned)
	{
		viewangles[0] = pitch;
		viewangles[1] = yaw;
	}
	CG_StepViewToRenderTime();
}
