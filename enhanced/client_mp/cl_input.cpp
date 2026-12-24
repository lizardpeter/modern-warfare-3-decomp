// enhanced/client_mp/cl_input.cpp: mouse look without acceleration or smoothing (P0001; B0002, B0003), in MW2019's
// units (P0002). From black-ops-2-decomp's P0002/P0003.
//
// CL_MouseMove as in the Store build (src/client_mp/cl_input.cpp), with these changes:
// - MW2019 sensitivity (P0002): one count turns the view by m_sens * 0.0066 degrees, at any field of view, hip fire
//   and aiming down sights alike. The menu's sensitivity (the sensitivity dvar), the cgame's FOV scale and m_yaw no
//   longer apply; m_pitch's sign still inverts the pitch (the menu's option), and 0 still stops it. The moves the
//   mouse makes with +strafe or without free look use the counts scaled as the original's at sensitivity
//   m_sens * 0.3 and the FOV scale 1.
// - The view angles are kept in double precision between calls, so the same movement over more frames (higher
//   polling and frame rates) ends at the same angle. Anything else that changes them (spawning, aim assist) is
//   picked up the next time.
// - No acceleration (P0001): cl_mouseAccel has no effect. No smoothing (P0001): this frame's movement only; m_filter
//   has no effect.
// - The yaw is brought back within [-180, 180) at the end, so its precision doesn't wear down after many turns the
//   same way (B0003).
// The rest (the speed caps, the ladder and frozen check, aim assist, the airburst sight) is as the original.
#include <math.h>

#include "client_mp/client_mp.h"
#include "enhanced/camera_latch.h"
#include "universal/com_math.h"

// MW2019's mouse scale: degrees per count per unit of m_sens
#define MOUSE_DEGREES_PER_COUNT 0.0066
// The original's turn per scaled count at its default m_yaw: the moves take the counts scaled to it
#define MOUSE_ORIGINAL_YAW 0.022

const dvar_t *m_sens;  // MW2019 units: registered on first use (CL_MouseSensitivity)

// This frame's movement and the start of the next frame's; no averaging with the last frame (m_filter).
static void CL_TakeMouseMovement(clientActive_t *cl, float *mx, float *my)
{
	*mx = (float)cl->mouseDx[cl->mouseIndex];
	*my = (float)cl->mouseDy[cl->mouseIndex];
	cl->mouseIndex ^= 1;
	cl->mouseDx[cl->mouseIndex] = 0;
	cl->mouseDy[cl->mouseIndex] = 0;
}

// Store 1400C90F0, for its other caller (the remote-control view, 1400C9940): this frame's movement scaled by the
// sensitivity and the FOV scale, without cl_mouseAccel or m_filter.
void CL_GetMouseMovementWithSensitivity(clientActive_t *cl, float *mx, float *my)
{
	float scale;

	CL_TakeMouseMovement(cl, mx, my);
	scale = sensitivity->current.value * cl->cgameFOVSensitivityScale;
	*mx = scale * *mx;
	*my = scale * *my;
}

// m_sens, registered the first time the mouse moves the view (the dvar system is up by then). A value the config
// set before that (seta m_sens ...) is kept: registering a dvar that already exists takes its value.
static float CL_MouseSensitivity()
{
	if (!m_sens)
		m_sens = Dvar_RegisterFloat("m_sens", 1.5f, 0.01f, 100.0f, DVAR_ARCHIVE,
		                            "Mouse sensitivity in MW2019 units: 0.0066 degrees per count each, at any "
		                            "field of view");
	return m_sens->current.value;
}

// The view angles (pitch, yaw) as this file last wrote them, in double precision. A float that differs from the
// one written was changed elsewhere: it is taken as it is.
static double s_viewAngles[2];
static float s_viewAnglesWritten[2];

static double CL_ViewAngle(clientActive_t *cl, int axis)
{
	if (!(cl->clViewangles[axis] == s_viewAnglesWritten[axis]))
		s_viewAngles[axis] = cl->clViewangles[axis];
	return s_viewAngles[axis];
}

static void CL_SetViewAngle(clientActive_t *cl, int axis, double angle)
{
	s_viewAngles[axis] = angle;
	s_viewAnglesWritten[axis] = (float)angle;
	cl->clViewangles[axis] = s_viewAnglesWritten[axis];
}

// The view's yaw back into [-180, 180) by whole turns (B0003): exact, and the commands' short angles don't change,
// since they wrap at 360.
static void CL_WrapViewYaw(clientActive_t *cl)
{
	double yaw = CL_ViewAngle(cl, 1);
	if (yaw >= 180.0 || yaw < -180.0)
	{
		yaw = fmod(yaw, 360.0);  // exact: the remainder of two doubles is representable
		if (yaw >= 180.0)
			yaw -= 360.0;
		else if (yaw < -180.0)
			yaw += 360.0;
		CL_SetViewAngle(cl, 1, yaw);
	}
}

// A speed cap the cgame sets (vehicles, turrets): the turn limited to cap degrees a second over this frame
static double CL_CapTurn(double turn, float cap)
{
	double limit;

	if (!(cap > 0.0f))
		return turn;
	limit = (double)frame_msec * cap * 0.001;
	return turn > limit ? limit : turn < -limit ? -limit : turn;
}

// P0043: what more of the mouse's movement would do to the view the way CL_MouseMove below does it; nothing where it goes to
// moving the player or a speed cap holds the turn back.
static void CL_LatchMouse(clientActive_t *cl, LocalClientNum_t localClientNum, double degreesPerCount, float countsX, float countsY)
{
	const double radiansPerCount = degreesPerCount * 0.017453292519943295;
	const float pitchSign = m_pitch->current.value > 0.0f ? 1.0f : m_pitch->current.value < 0.0f ? -1.0f : 0.0f;
	const bool follows = !playersKb[localClientNum][KB_STRAFE].active
		&& (playersKb[localClientNum][KB_MLOOK].active || cl_freelook->current.enabled)
		&& !(cl->cgameMaxYawSpeed > 0.0f) && !(cl->cgameMaxPitchSpeed > 0.0f) && !CL_Demo_IsPlaying(localClientNum);
	const float most = fabsf(countsX) > fabsf(countsY) ? fabsf(countsX) : fabsf(countsY);
	CameraLatch_MouseTurned(follows, (float)-radiansPerCount, pitchSign * (float)radiansPerCount, most * (float)radiansPerCount);
}

void CL_MouseMove(LocalClientNum_t localClientNum, usercmd_s *cmd, float frametime_base)
{
	clientActive_t *cl;
	float countsX;
	float countsY;
	float sens;
	double degreesPerCount;
	float scale;
	float mx;
	float my;
	float pitchScale;
	AimInput aimInput;
	AimOutput aimOutput;
	unsigned int markDistance;

	cl = CL_GetLocalClientGlobals(localClientNum);
	if (!frame_msec)
	{
		CameraLatch_MouseHeld();
		return;  // the movement waits for the next frame, as in the original
	}
	CL_TakeMouseMovement(cl, &countsX, &countsY);
	sens = CL_MouseSensitivity();
	if ((cl->ps.pm_flags & PMF_ON_LADDER_OR_FROZEN) && !CL_Demo_IsPlaying(localClientNum))
	{
		CameraLatch_MouseTurned(false, 0.0f, 0.0f, 0.0f);
		return;
	}

	degreesPerCount = (double)sens * MOUSE_DEGREES_PER_COUNT;
	scale = sens * (float)(MOUSE_DEGREES_PER_COUNT / MOUSE_ORIGINAL_YAW);  // the original's sensitivity * FOV scale
	mx = countsX * scale;
	my = countsY * scale;
	CL_LatchMouse(cl, localClientNum, degreesPerCount, countsX, countsY);
	if (mx != 0.0f || my != 0.0f)
	{
		if (playersKb[localClientNum][KB_STRAFE].active)
			cmd->rightmove = ClampChar(cmd->rightmove + (int)floor(mx * m_side->current.value + 0.5f));
		else
			CL_SetViewAngle(cl, 1, CL_ViewAngle(cl, 1) - CL_CapTurn(countsX * degreesPerCount, cl->cgameMaxYawSpeed));

		if ((!playersKb[localClientNum][KB_MLOOK].active && !cl_freelook->current.enabled)
		    || playersKb[localClientNum][KB_STRAFE].active)
		{
			cmd->forwardmove = ClampChar(cmd->forwardmove - (int)floor(my * m_forward->current.value + 0.5f));
		}
		else
		{
			pitchScale = m_pitch->current.value;  // its sign: inverted (the menu's option), or 0: no pitch
			CL_SetViewAngle(cl, 0, CL_ViewAngle(cl, 0)
			                + CL_CapTurn(countsY * degreesPerCount
			                             * (pitchScale > 0.0f ? 1.0 : pitchScale < 0.0f ? -1.0 : 0.0),
			                             cl->cgameMaxPitchSpeed));
		}
	}

	aimInput.deltaTime = frametime_base;
	aimInput.deltaTimeScaled = (float)cls.frametime * 0.001f;
	aimInput.pitch = cl->clViewangles[0];
	aimInput.pitchAxis = 0.0f;
	aimInput.pitchMax = 0.0f;
	aimInput.yaw = cl->clViewangles[1];
	aimInput.yawAxis = 0.0f;
	aimInput.yawMax = 0.0f;
	aimInput.forwardAxis = 0.0f;
	aimInput.rightAxis = 0.0f;
	aimInput.buttons = cmd->buttons;
	aimInput.localClientNum = LOCAL_CLIENT_0;
	AimAssist_UpdateGamePadInput(&aimInput, &aimOutput);
	cl->clViewangles[0] = aimOutput.pitch;
	cl->clViewangles[1] = aimOutput.yaw;
	cmd->meleeChargeEnt = aimOutput.meleeChargeEnt;
	cmd->meleeChargeDist = aimOutput.meleeChargeDist;
	CL_WrapViewYaw(cl);  // after aim assist, which may turn the view too

	if (CG_GetAirburstMarkDistance(localClientNum, &cl->ps, cmd->buttons, &markDistance))
	{
		cmd->buttons |= 0x8000000;
		cmd->airburstMarkDistance = (unsigned short)markDistance;
	}
}

// -- Fixed 5 ms user commands (P0033; B0026, B0028) ------------------------------------------------------------------
//
// The original makes one command a frame, stamped with cl.serverTime: the movement the server and prediction run
// (Pmove, in steps of the commands' msec) depends on the frame rate, and the 128-command ring prediction replays
// covers 128 frames, 381 ms at 333 fps. Here the commands come at fixed 5 ms ticks of cl.serverTime instead:
// - CreateCmd still runs every frame, so the view follows the mouse every frame and the keys are measured as before.
// - One command is stored for each multiple of 5 ms of cl.serverTime passed since the last stored one (none on most
//   frames above 200 fps, several below), stamped with that tick. Its angles are interpolated between the two frames
//   around the tick (exactly the frame's at a tick on the frame); its buttons are every button held or pressed in a
//   frame since the last command, so a press in a frame without a tick isn't lost; the rest is the frame's.
// - A command's time never goes back: after a small correction of cl.serverTime backwards the next tick waits for it.
//   After a reset (connecting, a new map, a jump of over a second) the ticks start again from it; after a long
//   stall at most 24 commands are made at once (24 is under the packet's 32 with the default cl_maxpackets 30 and
//   cl_packetdup 2), the ticks skipping the rest.
// The ring then covers 635 ms at any frame rate, and every player moves as at 200 fps. The view is drawn at the
// render time from the last command's prediction (enhanced/cgame_mp/cg_view_hook.cpp).
#define CMD_TICK_MSEC 5
#define CMD_MAX_TICKS_A_FRAME 24

struct CommandTicks
{
	bool valid;
	int lastTick;        // the last stored command's serverTime
	int lastFrameTime;   // the last frame's cl.serverTime and its command's angles
	int lastFrameAngles[3];
	int heldButtons;     // buttons since the last stored command
};
static CommandTicks s_ticks;

static int CL_TickFloor(int time)
{
	int r = time % CMD_TICK_MSEC;
	return r < 0 ? time - r - CMD_TICK_MSEC : time - r;
}

// The 16-bit angle a fraction of the way from `from` to `to`, the short way round.
static int CL_LerpShortAngle(int from, int to, int num, int den)
{
	int delta = (short)(unsigned short)(to - from);
	int step = (int)(((long long)delta * num + (delta < 0 ? -den / 2 : den / 2)) / den);
	return (from + step) & 0xFFFF;
}

void CL_ResetCommandTicks()
{
	s_ticks.valid = false;
}

// Store 1400C8110
void CL_CreateNewCommands(LocalClientNum_t localClientNum)
{
	if (clientUIActives[localClientNum].connectionState < STORE_CA_PRIMED)
		return;
	if (CL_Demo_IsCapturingScreenshot())
		return;
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	clientMigState_t migrationState = clientUIActives[localClientNum].migrationState;
	if (migrationState != CMSTATE_INACTIVE && migrationState != CMSTATE_NEWHOSTCONNECT)
	{
		int cmdNumber = ++cl->cmdNumber;
		MSG_SetDefaultUserCmd(&cl->ps, &cl->cmds[cmdNumber & 0x7F]);
		s_ticks.valid = false;
		return;
	}

	usercmd_s cmd = CreateCmd(localClientNum);
	int now = cmd.serverTime;
	if (!s_ticks.valid || now - s_ticks.lastTick < -1000 || now - s_ticks.lastTick > 1000)
	{
		s_ticks.valid = true;
		s_ticks.lastTick = CL_TickFloor(now) - CMD_TICK_MSEC;
		s_ticks.lastFrameTime = s_ticks.lastTick;
		for (int i = 0; i < 3; ++i)
			s_ticks.lastFrameAngles[i] = cmd.angles[i];
		s_ticks.heldButtons = 0;
	}
	s_ticks.heldButtons |= cmd.buttons;

	int first = s_ticks.lastTick + CMD_TICK_MSEC;
	int last = CL_TickFloor(now);
	if ((last - first) / CMD_TICK_MSEC + 1 > CMD_MAX_TICKS_A_FRAME)
		first = last - (CMD_MAX_TICKS_A_FRAME - 1) * CMD_TICK_MSEC;
	int span = now - s_ticks.lastFrameTime;
	for (int tick = first; tick <= last; tick += CMD_TICK_MSEC)
	{
		usercmd_s *out = &cl->cmds[++cl->cmdNumber & 0x7F];
		*out = cmd;
		out->serverTime = tick;
		out->buttons = s_ticks.heldButtons;
		if (tick > s_ticks.lastFrameTime && span > 0)  // at the frame's own tick: exactly its angles
		{
			for (int i = 0; i < 3; ++i)
				out->angles[i] = CL_LerpShortAngle(s_ticks.lastFrameAngles[i], cmd.angles[i],
				                                   tick - s_ticks.lastFrameTime, span);
		}
		s_ticks.lastTick = tick;
	}
	if (first <= last)
		s_ticks.heldButtons = 0;
	s_ticks.lastFrameTime = now;
	for (int i = 0; i < 3; ++i)
		s_ticks.lastFrameAngles[i] = cmd.angles[i];
}
