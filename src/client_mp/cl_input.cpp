// client_mp/cl_input.cpp: keyboard, mouse and command generation.
//
// Each function: the reference VA (iw5mp_xenon) and original line from its PDB, then the Store VA (iw5mp_ship,
// records/names.tsv). The Store build is the behaviour tested (docs/store-build.md, Mouse input).
#define IW5_ASSERT_FILE "c:\\trees\\iw5build4-iw\\iw5\\code_source\\src\\client_mp\\cl_input.cpp"
#include <iw5_assert.h>
#include <math.h>
#include <string.h>
#include <windows.h>

#include "win32/win_local.h"

#include "client_mp/client_mp.h"
#include "cgame_mp/cg_local_mp.h"
#include "client/keys.h"
#include "client_demo/cl_demo.h"
#include "universal/com_math.h"

extern int com_frameTime;

// 823388E0  client_mp/cl_input.cpp:89  Store 1400CA450
bool IN_IsTempStanceKeyActive(LocalClientNum_t localClientNum)
{
	const kbutton_t *keys = playersKb[localClientNum];
	return keys[KB_PRONE].active || keys[KB_DOWN].active;
}

// 82338920  client_mp/cl_input.cpp:95  Store 1400CA480
// Two different physical keys may hold one button. Repeats and a third binding do nothing.
void IN_KeyDown(kbutton_t *button, int key, unsigned int time)
{
	if (button->down[0] == key || button->down[1] == key)
		return;
	if (!button->down[0])
		button->down[0] = key;
	else if (!button->down[1])
		button->down[1] = key;
	else
		return;

	if (button->active)
		return;
	button->downtime = time;
	button->active = true;
	button->wasPressed = true;
}

// 82338988  client_mp/cl_input.cpp:129  Store 1400CA4B0
void IN_KeyUp(kbutton_t *button, int key, unsigned int time)
{
	if (button->down[0] == key)
		button->down[0] = 0;
	else if (button->down[1] == key)
		button->down[1] = 0;
	else
		return;

	if (button->down[0] || button->down[1])
		return;
	button->active = false;
	button->msec += time ? time - button->downtime : frame_msec >> 1;
}

// 82338BC0  client_mp/cl_input.cpp:275  Store 1400C9480
// Consume a button's held fraction of this frame. The Store tests the elapsed time as signed at zero, then
// compares it with frame_msec as unsigned. A zero downtime replaces the accumulated time instead of adding to it.
float CL_KeyState(kbutton_t *button)
{
	unsigned int msec = button->msec;
	button->msec = 0;
	if (button->active)
	{
		unsigned int now = com_frameTime;
		msec = button->downtime ? msec + (now - button->downtime) : now;
		button->downtime = now;
	}
	if ((int)msec <= 0)
		return 0.0f;
	if (msec >= frame_msec)
		return 1.0f;
	return (float)msec / (float)frame_msec;
}

// 82338CC0  client_mp/cl_input.cpp:305  Store 1400C9D30
void CL_SetStance(LocalClientNum_t localClientNum, StanceState stance)
{
	if (!IN_IsTempStanceKeyActive(localClientNum))
		CL_GetLocalClientGlobals(localClientNum)->stance = stance;
}

// 82339860  client_mp/cl_input.cpp:638  (inlined in Store CreateCmd)
static inline void AdjustViewanglesForKeyboard(LocalClientNum_t localClientNum)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	if (cl->snap.ps.pm_flags & PMF_ON_LADDER_OR_FROZEN)
		return;
	kbutton_t *keys = playersKb[localClientNum];
	float step = (float)cls.frametime * 0.001f;
	if (keys[KB_SPEED].active)
		step *= cl_anglespeedkey->current.value;
	if (!keys[KB_STRAFE].active)
	{
		float yaw = cl_yawspeed->current.value;
		if (cl->cgameMaxYawSpeed > 0.0f)
			yaw = yaw < cl->cgameMaxYawSpeed ? yaw : cl->cgameMaxYawSpeed;
		yaw *= step;
		cl->clViewangles[YAW] -= CL_KeyState(&keys[KB_RIGHT]) * yaw;
		cl->clViewangles[YAW] += CL_KeyState(&keys[KB_LEFT]) * yaw;
	}
	float pitch = cl_pitchspeed->current.value;
	if (cl->cgameMaxPitchSpeed > 0.0f)
		pitch = pitch < cl->cgameMaxPitchSpeed ? pitch : cl->cgameMaxPitchSpeed;
	pitch *= step;
	cl->clViewangles[PITCH] -= CL_KeyState(&keys[KB_LOOKUP]) * pitch;
	cl->clViewangles[PITCH] += CL_KeyState(&keys[KB_LOOKDOWN]) * pitch;
}

// 823399F8  client_mp/cl_input.cpp:681  (inlined in the Store build)
static inline void CL_StanceButtonUpdate(clientActive_t *cl)
{
	// The Store uses a fixed 300 ms rather than cl_stanceHoldTime.
	if (cl->stanceHeld && (int)((unsigned int)com_frameTime - cl->stanceTime) >= 300)
	{
		cl->stanceHeld = false;
		cl->stance = cl->stancePosition == CL_STANCE_PRONE ? CL_STANCE_STAND : CL_STANCE_PRONE;
	}
}

// 82339AE8  client_mp/cl_input.cpp:708  (inlined in the Store build)
static inline void CL_AddCurrentStanceToCmd(clientActive_t *cl, usercmd_s *cmd)
{
	cmd->buttons &= ~(0x1000 | 0x200 | 0x100);
	if (cl->stance == CL_STANCE_CROUCH)
		cmd->buttons |= 0x200;
	else if (cl->stance == CL_STANCE_PRONE)
		cmd->buttons |= 0x100;
}

// 82339D28  client_mp/cl_input.cpp:791  Store 1400C9270
void CL_KeyMove(LocalClientNum_t localClientNum, usercmd_s *cmd)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	kbutton_t *keys = playersKb[localClientNum];

	if (IN_IsTempStanceKeyActive(localClientNum))
	{
		cl->stance = CL_STANCE_STAND;
		cmd->buttons &= ~(0x1000 | 0x200 | 0x100);
		cmd->buttons |= 0x1000 | (keys[KB_PRONE].active ? 0x100 : 0x200);
	}
	else
	{
		CL_StanceButtonUpdate(cl);
		CL_AddCurrentStanceToCmd(cl, cmd);
	}

	cmd->buttons &= ~(0x800 | 0x10000000);
	if (keys[KB_SPEED].active != cl->usingAds)
		cmd->buttons |= 0x800;
	if (cl->usingAds && !keys[KB_SPEED].active)
		cmd->buttons |= 0x10000000;

	// Truncate each contribution independently before combining opposite keys.
	int side = (int)(CL_KeyState(&keys[KB_MOVERIGHT]) * 127.0f);
	side += (int)(CL_KeyState(&keys[KB_MOVELEFT]) * -127.0f);
	int forward = (int)(CL_KeyState(&keys[KB_FORWARD]) * 127.0f);
	forward += (int)(CL_KeyState(&keys[KB_BACK]) * -127.0f);

	if (!keys[KB_BACK].active)
	{
		if (keys[KB_SPRINT].active || keys[KB_SPRINT].wasPressed)
		{
			cmd->buttons |= 2;
			keys[KB_SPRINT].wasPressed = false;
		}
		else
			cmd->buttons &= ~2;
	}
	if (keys[KB_STRAFE].active && !(cmd->buttons & 2))
	{
		side += (int)(CL_KeyState(&keys[KB_RIGHT]) * 127.0f);
		side += (int)(CL_KeyState(&keys[KB_LEFT]) * -127.0f);
	}
	cmd->forwardmove = ClampChar(forward);
	cmd->rightmove = ClampChar(side);
}

// 8233A3C8  client_mp/cl_input.cpp:1128  (inlined in the Store build)
// This frame's mouse movement (with m_filter, averaged with the last frame's), and starts the next frame's.
static inline void CL_GetMouseMovement(clientActive_t *cl, float *mx, float *my)
{
	iassert_at(1129, mx);
	iassert_at(1130, my);

	if (m_filter->current.enabled)
	{
		*mx = (float)(cl->mouseDx[0] + cl->mouseDx[1]) * 0.5f;
		*my = (float)(cl->mouseDy[0] + cl->mouseDy[1]) * 0.5f;
	}
	else
	{
		*mx = (float)cl->mouseDx[cl->mouseIndex];
		*my = (float)cl->mouseDy[cl->mouseIndex];
	}
	cl->mouseIndex ^= 1;
	cl->mouseDx[cl->mouseIndex] = 0;
	cl->mouseDy[cl->mouseIndex] = 0;
}

// 8233A530  client_mp/cl_input.cpp:1149  Store 1400C90F0
// The movement scaled by sensitivity, cl_mouseAccel (by the movement's speed in counts per millisecond) and the
// field of view's scale.
void CL_GetMouseMovementWithSensitivity(clientActive_t *cl, float *mx, float *my)
{
	float rate;
	float accelSensitivity;

	CL_GetMouseMovement(cl, mx, my);
	rate = sqrtf(*mx * *mx + *my * *my) / (float)frame_msec;
	accelSensitivity = (rate * cl_mouseAccel->current.value + sensitivity->current.value) * cl->cgameFOVSensitivityScale;
	*mx = accelSensitivity * *mx;
	*my = accelSensitivity * *my;
}

// 8233A620  client_mp/cl_input.cpp:1170  Store 1400C9640
// The mouse's movement into the view angles (or, while strafing or without mouse look, into the move axes), each
// turn capped by the cgame's speed limit for this frame. The cap is minss/maxss in the Store build, so a NaN turn
// passes through it (Ghidra shows the two as <= comparisons, which would clamp it). The Store revision then runs aim assist on the new angles,
// with no stick input, and takes the airburst mark distance (the Xbox reference clears the melee charge instead).
void CL_MouseMove(LocalClientNum_t localClientNum, usercmd_s *cmd, float frametime_base)
{
	clientActive_t *cl;
	float mx;
	float my;
	float cap;
	float capped;
	AimInput aimInput;
	AimOutput aimOutput;
	unsigned int markDistance;

	cl = CL_GetLocalClientGlobals(localClientNum);
	if (!frame_msec)
		return;
	CL_GetMouseMovementWithSensitivity(cl, &mx, &my);
	if ((cl->snap.ps.pm_flags & PMF_ON_LADDER_OR_FROZEN) && !CL_Demo_IsPlaying(localClientNum))
		return;

	if (mx != 0.0f || my != 0.0f)
	{
		if (playersKb[localClientNum][KB_STRAFE].active)
		{
			cmd->rightmove = ClampChar(cmd->rightmove + (int)floor(mx * m_side->current.value + 0.5f));
		}
		else
		{
			mx = mx * m_yaw->current.value;
			if (cl->cgameMaxYawSpeed > 0.0f)
			{
				cap = (float)frame_msec * cl->cgameMaxYawSpeed * 0.001f;
				capped = cap < mx ? cap : mx;         // minss: a NaN mx passes through
				mx = -cap > capped ? -cap : capped;  // maxss
			}
			cl->clViewangles[1] = cl->clViewangles[1] - mx;
		}

		if ((!playersKb[localClientNum][KB_MLOOK].active && !cl_freelook->current.enabled)
		    || playersKb[localClientNum][KB_STRAFE].active)
		{
			cmd->forwardmove = ClampChar(cmd->forwardmove - (int)floor(my * m_forward->current.value + 0.5f));
		}
		else
		{
			my = my * m_pitch->current.value;
			if (cl->cgameMaxPitchSpeed > 0.0f)
			{
				cap = (float)frame_msec * cl->cgameMaxPitchSpeed * 0.001f;
				capped = cap < my ? cap : my;         // minss: a NaN my passes through
				my = -cap > capped ? -cap : capped;  // maxss
			}
			cl->clViewangles[0] = cl->clViewangles[0] + my;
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
	// SetMeleeChargeCmd (inlined)
	cmd->meleeChargeEnt = aimOutput.meleeChargeEnt;
	cmd->meleeChargeDist = aimOutput.meleeChargeDist;

	// CL_UpdateAirburstMarkDistance (inlined)
	if (CG_GetAirburstMarkDistance(localClientNum, &cl->snap.ps, cmd->buttons, &markDistance))
	{
		cmd->buttons |= 0x8000000;
		cmd->airburstMarkDistance = (unsigned short)markDistance;
	}
}

// Store 1400C7DA0 (also inlined in CL_MouseEvent)
void sub_1400C7DA0(int clip)
{
	if (!clip)
	{
		ClipCursor(0);
		return;
	}
	RECT clientRect;
	POINT topLeft;
	POINT bottomRight;
	GetClientRect(g_wv.hWnd, &clientRect);
	topLeft.x = clientRect.left;
	topLeft.y = clientRect.top;
	bottomRight.x = clientRect.right;
	bottomRight.y = clientRect.bottom;
	ClientToScreen(g_wv.hWnd, &topLeft);
	ClientToScreen(g_wv.hWnd, &bottomRight);
	clientRect.left = topLeft.x;
	clientRect.top = topLeft.y;
	clientRect.right = bottomRight.x;
	clientRect.bottom = bottomRight.y;
	ClipCursor(&clientRect);
}

// Store 1400C94E0 (the PC layer: not in the reference build)
// Mouse motion: to a menu that has the keys (unless it's the scoreboard outside a demo menu, or cl_bypassMouseInput
// is set), with the cursor free; otherwise, in game (from CA_PRIMED, or disconnected), the cursor is hidden and kept
// in the window and the motion accumulated for CL_MouseMove. Returns whether the cursor should be recentred.
bool CL_MouseEvent(int x, int y, int dx, int dy)
{
	bool demoMenuOpen;
	bool inGame;
	clientActive_t *cl;

	demoMenuOpen = sub_1400C42A0(LOCAL_CLIENT_0);
	if ((clientUIActives[0].keyCatchers & KEYCATCH_UI)
	    && (UI_GetActiveMenu(LOCAL_CLIENT_0) != UIMENU_SCOREBOARD || demoMenuOpen)
	    && !cl_bypassMouseInput->current.enabled)
	{
		UI_MouseEvent(LOCAL_CLIENT_0, x, y);
		ClipCursor(0);
		return false;
	}

	inGame = (unsigned)(clientUIActives[0].connectionState - CA_CINEMATIC) > CA_LOADING - CA_CINEMATIC;
	IN_ShowSystemCursor(FALSE);
	if (!inGame)
	{
		ClipCursor(0);
		return false;
	}
	sub_1400C7DA0(1);
	cl = CL_GetLocalClientGlobals(LOCAL_CLIENT_0);
	cl->mouseDx[cl->mouseIndex] += dx;
	cl->mouseDy[cl->mouseIndex] += dy;
	return true;
}

// Store 1400CA440
// Whether the first local client holds +talk: Record_QueueAudioDataForEncoding (14020BC80) encodes and sends the
// microphone only then, and the local talking icon shows.
bool IN_IsTalkKeyHeld()
{
	return playersKb[0][KB_TALK].active;
}

// 8233A8F0  client_mp/cl_input.cpp:1278  (inlined in the Store build)
static inline void CL_UpdateCmdButton(kbutton_t &key, int mask, usercmd_s *cmd)
{
	if (key.active || key.wasPressed)
		cmd->buttons |= mask;
	key.wasPressed = false;
}

// 8233A950  client_mp/cl_input.cpp:1296  Store 1400C7E40
void CL_CmdButtons(LocalClientNum_t localClientNum, usercmd_s *cmd)
{
	kbutton_t *keys = playersKb[localClientNum];
	CL_UpdateCmdButton(keys[KB_ATTACK], 1, cmd);
	CL_UpdateCmdButton(keys[KB_BREATH], 0x2000, cmd);
	CL_UpdateCmdButton(keys[KB_ZOOM], 0x4000000, cmd);
	CL_UpdateCmdButton(keys[KB_FRAG], 0x4000, cmd);
	CL_UpdateCmdButton(keys[KB_OFFHANDSECONDARY], 0x8000, cmd);
	CL_UpdateCmdButton(keys[KB_MELEE], 4, cmd);
	CL_UpdateCmdButton(keys[KB_ACTIVATE], 8, cmd);
	CL_UpdateCmdButton(keys[KB_RELOAD], 0x10, cmd);
	CL_UpdateCmdButton(keys[KB_USE_RELOAD], 0x20, cmd);
	CL_UpdateCmdButton(keys[KB_PRONE], 0x100, cmd);
	CL_UpdateCmdButton(keys[KB_CROUCH], 0x200, cmd);
	CL_UpdateCmdButton(keys[KB_UP], 0x400, cmd);
	CL_UpdateCmdButton(keys[KB_THROW], 0x80000, cmd);

	if (clientUIActives[0].keyCatchers && !cl_bypassMouseInput->current.enabled
	    && UI_GetActiveMenu(localClientNum) != UIMENU_SCOREBOARD)
		cmd->buttons |= 0x800000;

	if (clientUIActives[0].connectionState > 5)
	{
		int pmType = CL_GetLocalClientGlobals(localClientNum)->snap.ps.pm_type;
		if (pmType == 2 || pmType == 3 || pmType == 5)
			CL_UpdateCmdButton(keys[KB_ANYUP], 0x400, cmd);
	}
}

void sub_14001DC20(int);  // empty Store stub, called with the offhand weapon

// 8233AD80  client_mp/cl_input.cpp:1356  Store 1400C8FF0
void CL_FinishMove(LocalClientNum_t localClientNum, usercmd_s *cmd)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	cmd->weapon = cl->cgameUserCmdWeapon;
	cmd->offHand = cl->cgameUserCmdOffHand;
	if (cl->cgameUserCmdAlternate)
		cmd->buttons |= 0x400000;
	else
		cmd->buttons &= ~0x400000;
	sub_14001DC20(cmd->offHand);
	cmd->serverTime = cl->serverTime;
	for (int i = 0; i < 3; ++i)
	{
		float angle = cl->clViewangles[i] + cl->cgameKickAngles[i];
		cmd->angles[i] = (int)floor(angle * (65536.0f / 360.0f) + 0.5f) & 0xFFFF;
	}
	cmd->buttons |= cl->cgameExtraButtons;
	cl->cgameExtraButtons = 0;
}

// The Store clamps the low end with a branch, then minss with the input as the second operand.
static inline float ClampSelection(float value, float limit)
{
	if (value < 0.0f)
		return 0.0f;
	return limit < value ? limit : value;
}

// 8233AE58  client_mp/cl_input.cpp:1383  Store 1400CA500
// The PC client moves the selection with raw, optionally filtered mouse motion. With directional
// selection and the second mouse button down, the selection stays put and the second point moves.
bool LocationSelectionInput(LocalClientNum_t localClientNum, usercmd_s *cmd)
{
	cg_s *cg = &cgArray[0];
	if (!cg->predictedPlayerState.locationSelectionInfo)
	{
		Key_RemoveCatcher(localClientNum, ~8);
		return false;
	}
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	CL_AddCurrentStanceToCmd(cl, cmd);
	cmd->buttons |= 0x800000;

	bool directional = (cg->predictedPlayerState.locationSelectionInfo & 0x80) != 0;
	float aspect = cg->compassMapWorldSize[0] / cg->compassMapWorldSize[1];
	float step = (float)cg->frametime * 0.001f;
	float dx, dy;
	CL_GetMouseMovement(cl, &dx, &dy);
	bool rotate = directional && Key_IsDown(localClientNum, 201);
	float *point = rotate ? cg->selectedLocationPrev : cg->selectedLocation;
	float speed = cg_mapLocationSelectionCursorSpeed->current.value;
	point[0] += dx * speed * step * 0.1f;
	point[1] += dy * aspect * speed * step * 0.1f;
	if (rotate)
	{
		vec2_t direction = {-(point[1] - cg->selectedLocation[1]), -(point[0] - cg->selectedLocation[0])};
		cg->selectedLocationAngle = AngleNormalize360(vectoyaw(direction));
	}
	else
	{
		cg->selectedLocationPrev[0] = point[0];
		cg->selectedLocationPrev[1] = point[1];
	}
	for (int i = 0; i < 2; ++i)
	{
		cg->selectedLocationPrev[i] = ClampSelection(cg->selectedLocationPrev[i], 1.0f);
		cg->selectedLocation[i] = ClampSelection(cg->selectedLocation[i], 1.0f);
	}
	cg->selectedLocationAngle = ClampSelection(cg->selectedLocationAngle, 360.0f);

	LocSelInputState state = playerKeys[localClientNum].locSelInputState;
	if (state == LOC_SEL_INPUT_CONFIRM)
	{
		cmd->buttons |= 0x10000;
		for (int i = 0; i < 2; ++i)
			cmd->selectedLoc[i] = (char)((int)floor(cg->selectedLocation[i] * 255.0f + 0.5f) - 128);
		cmd->selectedLocAngle = directional
		    ? (unsigned char)(int)floor(cg->selectedLocationAngle * (255.0f / 360.0f) + 0.5f)
		    : 0;
	}
	else if (state == LOC_SEL_INPUT_CANCEL)
		cmd->buttons |= 0x20000;
	return true;
}

// 8233B1F0  client_mp/cl_input.cpp:1498  (inlined in the Store build)
static inline char AxisvalueToChar(float axis)
{
	if (axis < -1.0f)
		axis = -1.0f;
	else if (axis > 1.0f)
		axis = 1.0f;
	return (char)(int)floor(axis * 127.0f + 0.5f);
}

// 8233B250  client_mp/cl_input.cpp:1505  Store 1400C9940
void CL_RemoteControlMove(LocalClientNum_t localClientNum, usercmd_s *cmd)
{
	kbutton_t *keys = playersKb[localClientNum];
	CL_UpdateCmdButton(keys[KB_ATTACK], 1, cmd);
	CL_UpdateCmdButton(keys[KB_ACTIVATE], 8, cmd);
	CL_UpdateCmdButton(keys[KB_USE_RELOAD], 0x20, cmd);
	CL_UpdateCmdButton(keys[KB_FRAG], 0x4000, cmd);
	CL_UpdateCmdButton(keys[KB_OFFHANDSECONDARY], 0x8000, cmd);
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	CL_AddCurrentStanceToCmd(cl, cmd);
	cmd->buttons |= 0x100000;

	float mx, my;
	CL_GetMouseMovementWithSensitivity(cl, &mx, &my);
	float yaw = -m_yaw->current.value * mx;
	float pitch = my * m_pitch->current.value;
	float forward = CL_KeyState(&keys[KB_FORWARD]);
	forward -= CL_KeyState(&keys[KB_BACK]);
	float side = CL_KeyState(&keys[KB_MOVERIGHT]);
	side -= CL_KeyState(&keys[KB_MOVELEFT]);
	float up = (cmd->buttons & 0x4000) ? 1.0f : 0.0f;
	if (cmd->buttons & 0x8000)
		up -= 1.0f;

	cmd->remoteControlAngles[0] = AxisvalueToChar(pitch);
	cmd->remoteControlAngles[1] = AxisvalueToChar(yaw);
	cmd->remoteControlMove[0] = AxisvalueToChar(forward);
	cmd->remoteControlMove[1] = AxisvalueToChar(side);
	cmd->remoteControlMove[2] = AxisvalueToChar(up);
}

float Com_ViewScaleMsec(float msec);

// 8233B528  client_mp/cl_input.cpp:1582  Store 1400CA1D0
usercmd_s CreateCmd(LocalClientNum_t localClientNum)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	float oldPitch = cl->clViewangles[PITCH];
	AdjustViewanglesForKeyboard(localClientNum);
	usercmd_s cmd;
	memset(&cmd, 0, sizeof(cmd));

	bool demo = CL_Demo_IsPlaying(localClientNum);
	if ((cl->snap.ps.pm_flags & 0x80000) && !demo)
		CL_RemoteControlMove(localClientNum, &cmd);
	else if (!Key_IsCatcherActive(localClientNum, 8) || demo || !LocationSelectionInput(localClientNum, &cmd))
	{
		CL_CmdButtons(localClientNum, &cmd);
		CL_KeyMove(localClientNum, &cmd);
		CL_MouseMove(localClientNum, &cmd, Com_ViewScaleMsec(cls.frametime_base));

		float &pitch = cl->clViewangles[PITCH];
		if (pitch - oldPitch > 90.0f)
			pitch = oldPitch + 90.0f;
		else if (oldPitch - pitch > 90.0f)
			pitch = oldPitch - 90.0f;
		if (CL_Demo_IsFollowCamera(localClientNum))
			CL_ClampViewAngle(localClientNum, PITCH, -30.0f, 60.0f);
		if (CL_Demo_IsFreeCamera(localClientNum))
		{
			if (pitch > 180.0f)
				pitch -= 360.0f;
			CL_ClampViewAngle(localClientNum, PITCH, -88.0f, 88.0f);
		}
	}
	CL_FinishMove(localClientNum, &cmd);
	return cmd;
}

// Store 1400C8110  client_mp/cl_input.cpp
// One user command a call: the next number in the 128-command ring, built by CreateCmd, or the snapshot's player
// state as a default command while the client migrates to a new host.
void CL_CreateNewCommands(LocalClientNum_t localClientNum)
{
	if (clientUIActives[localClientNum].connectionState < STORE_CA_PRIMED)
		return;
	if (CL_Demo_IsCapturingScreenshot())
		return;
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	int cmdNumber = ++cl->cmdNumber;
	clientMigState_t migrationState = clientUIActives[localClientNum].migrationState;
	if (migrationState != CMSTATE_INACTIVE && migrationState != CMSTATE_NEWHOSTCONNECT)
	{
		MSG_SetDefaultUserCmd(&cl->snap.ps, &cl->cmds[cmdNumber & 0x7F]);
		return;
	}
	cl->cmds[cmdNumber & 0x7F] = CreateCmd(localClientNum);
}

// 8233C090  client_mp/cl_input.cpp:2008  Store 1400C80A0
void CL_CreateCmdsDuringConnection(LocalClientNum_t localClientNum)
{
	connstate_t state = clientUIActives[0].connectionState;
	if (state >= 5 && state != STORE_CA_ACTIVE)
	{
		CL_SyncGpu(nullptr);
		CL_CreateNewCommands(localClientNum);
	}
}

// 8233C118  client_mp/cl_input.cpp:2024  Store 1400C80E0
void CL_CreateCmdsNoActiveFrame(LocalClientNum_t localClientNum)
{
	if (clientUIActives[0].connectionState == STORE_CA_ACTIVE)
	{
		CL_SyncGpu(nullptr);
		CL_CreateNewCommands(localClientNum);
	}
}

// Store 1400C9230  client_mp/cl_input.cpp
// CG_DrawActiveFrame calls it just before predicting: the input frame (once) and the frame's command.
void CL_Input(LocalClientNum_t localClientNum)
{
	if (clientUIActives[localClientNum].connectionState != STORE_CA_ACTIVE)
		return;
	if (CL_IsFirstActiveLocalClient(localClientNum))
	{
		cls.inputUpdatedPrevFrame = true;
		IN_Frame();
	}
	CL_CreateNewCommands(localClientNum);
}

// 8233C4D8  client_mp/cl_input.cpp:2139  Store 1400C7D60
void CL_ClearKeys(LocalClientNum_t localClientNum)
{
	memset(playersKb[localClientNum], 0, sizeof(playersKb[localClientNum]));
}
