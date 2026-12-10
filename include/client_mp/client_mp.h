// client_mp/client_mp.h, as far as the reconstruction needs it.
#pragma once

#include "qcommon/dvar.h"

enum LocalClientNum_t
{
	LOCAL_CLIENT_INVALID = -1,
	LOCAL_CLIENT_0 = 0,
};

// usercmd_s: no pointers, the same on x64 as in the reference.
struct usercmd_s
{
	int serverTime;
	int buttons;
	int angles[3];
	int weapon;
	int offHand;
	char forwardmove;
	char rightmove;
	unsigned short airburstMarkDistance;
	unsigned short meleeChargeEnt;
	unsigned char meleeChargeDist;
	char selectedLoc[2];
	unsigned char selectedLocAngle;
	char remoteControlAngles[2];
	char remoteControlMove[3];
};
static_assert(sizeof(usercmd_s) == 0x2C, "usercmd_s");

struct kbutton_t
{
	int down[2];
	unsigned int downtime;
	unsigned int msec;
	bool active;
	bool wasPressed;
};
static_assert(sizeof(kbutton_t) == 0x14, "kbutton_t");

// The Store build's playersKb: 30 buttons a client (600 bytes); the indices CL_MouseMove reads.
enum
{
	KB_STRAFE = 8,
	KB_MLOOK = 13,
	KB_TALK = 29,  // +talk: push to talk (IN_IsTalkKeyHeld)
	NUM_BUTTONS = 30,
};
extern kbutton_t playersKb[1][NUM_BUTTONS];

bool IN_IsTalkKeyHeld();

// playerState_s: only the start.
struct playerState_s
{
	int commandTime;
	int pm_type;
	int pm_time;
	int pm_flags;
};
#define PMF_ON_LADDER_OR_FROZEN 0x800  // CL_MouseMove ignores the mouse while it's set (outside demo playback)

// clientActive_t at its Store build offsets: the reference's minus 0xF8 from the snapshot on (the Xbox aligns the
// snapshot to 128 bytes; the Store has it at +8). Only the fields the reconstruction uses are named.
struct clientActive_t
{
	bool usingAds;
	int timeoutcount;
	playerState_s ps;  // snap.ps
	char unknown18[0x331C - 0x18];
	int snapServerTime;   // snap.serverTime: the newest snapshot's (CL_SetCGameTime reads 140E2208C)
	char unknown3320[0x3358 - 0x3320];
	int serverTime;       // the client's game time: the usercmds' and cg.time's (CL_SetCGameTime sets 140E220C8)
	int unknown335C;
	int serverTimeDelta;  // serverTime - cls.realtime as CL_SetCGameTime keeps it (140E220D0)
	char unknown3364[0x3420 - 0x3364];
	int mouseDx[2];
	int mouseDy[2];
	int mouseIndex;
	char unknown3434[0x3450 - 0x3434];
	float cgameFOVSensitivityScale;
	float cgameMaxPitchSpeed;
	float cgameMaxYawSpeed;
	char unknown345C[0x34F4 - 0x345C];
	float clViewangles[3];
	usercmd_s cmds[128];  // CL_CreateNewCommands writes cmds[cmdNumber & 0x7F]; CL_GetUserCmd (1400C6750) reads them
	int cmdNumber;
};
static_assert(__builtin_offsetof(clientActive_t, ps) == 0x8, "clientActive_t::snap.ps (Store layout)");
static_assert(__builtin_offsetof(clientActive_t, serverTime) == 0x3358, "clientActive_t::serverTime (Store 140E220C8)");
static_assert(__builtin_offsetof(clientActive_t, mouseDx) == 0x3420, "clientActive_t::mouseDx (Store layout)");
static_assert(__builtin_offsetof(clientActive_t, mouseIndex) == 0x3430, "clientActive_t::mouseIndex (Store layout)");
static_assert(__builtin_offsetof(clientActive_t, cgameFOVSensitivityScale) == 0x3450,
              "clientActive_t::cgameFOVSensitivityScale (Store layout)");
static_assert(__builtin_offsetof(clientActive_t, cgameMaxYawSpeed) == 0x3458, "clientActive_t::cgameMaxYawSpeed");
static_assert(__builtin_offsetof(clientActive_t, clViewangles) == 0x34F4, "clientActive_t::clViewangles");
static_assert(__builtin_offsetof(clientActive_t, cmds) == 0x3500, "clientActive_t::cmds (Store 140E22270)");
static_assert(__builtin_offsetof(clientActive_t, cmdNumber) == 0x4B00, "clientActive_t::cmdNumber (Store 140E23870)");

extern clientActive_t clients[1];  // the Store build's multiplayer client: one

inline clientActive_t *CL_GetLocalClientGlobals(LocalClientNum_t localClientNum)
{
	(void)localClientNum;
	return &clients[0];
}

// clientStatic_t at its Store offsets: the reference's without devGuiStarted (Com_Error tests uiStarted at +0x114).
// vidConfig: IN_Frame scales the cursor's client position by displayWidth / displayHeight (+0x188/+0x18C, the
// reference vidConfig_t's offsets +8/+0xC from +0x180) over two fields the reference's vidConfig_t doesn't have at
// +0x1C/+0x20 (isFullscreen, aspectRatioWindow there): the PC layout differs, and their names are inferred.
struct Font_s;
struct Material;

struct clientStatic_t
{
	char unknown0[0x108];
	int rendererStarted;  // SCR_UpdateFrame's inlined CL_DrawScreen tests it (141128E18), as the reference's +0x108
	char unknown10C[0x114 - 0x10C];
	int uiStarted;
	int frametime;
	float frametime_base;
	int realtime;
	bool gpuSyncedPrevFrame;     // R_SyncGpu already ran this frame (CL_RunOncePerClientFrame skips it once)
	bool inputUpdatedPrevFrame;  // IN_Frame already ran this frame
	char unknown126[0x168 - 0x126];
	Material *whiteMaterial;    // CL_InitRenderer (1400CE4F0): Material_RegisterHandle("white", 3)
	Material *consoleMaterial;  // "console"
	Font_s *consoleFont;        // R_RegisterFont("fonts/consoleFont", 3)
	char unknown180[0x188 - 0x180];
	int displayWidth;    // vidConfig.displayWidth (signed here: IN_Frame scales with imul / idiv)
	int displayHeight;   // vidConfig.displayHeight
	char unknown190[0x19C - 0x190];
	int windowWidth;     // inferred: the window's client width the cursor position is given in
	int windowHeight;    // inferred
};
static_assert(__builtin_offsetof(clientStatic_t, displayWidth) == 0x188, "clientStatic_t::vidConfig (Store layout)");
static_assert(__builtin_offsetof(clientStatic_t, windowWidth) == 0x19C, "clientStatic_t::vidConfig (Store layout)");
static_assert(__builtin_offsetof(clientStatic_t, frametime) == 0x118, "clientStatic_t::frametime (Store layout)");
static_assert(__builtin_offsetof(clientStatic_t, realtime) == 0x120, "clientStatic_t::realtime (Store 141128E30)");
static_assert(__builtin_offsetof(clientStatic_t, gpuSyncedPrevFrame) == 0x124, "clientStatic_t::gpuSyncedPrevFrame");
static_assert(__builtin_offsetof(clientStatic_t, rendererStarted) == 0x108, "clientStatic_t::rendererStarted (Store)");
static_assert(__builtin_offsetof(clientStatic_t, consoleFont) == 0x178, "clientStatic_t::consoleFont (Store layout)");
extern clientStatic_t cls;

extern unsigned int frame_msec;  // client_mp/cl_main_mp.cpp

// clientUIActive_t: the fields the mouse code reads, at the reference's offsets (no pointers before them).
enum connstate_t
{
	CA_DISCONNECTED = 0,
	CA_CINEMATIC = 1,
	CA_LOADING = 8,
	CA_PRIMED = 9,
	CA_ACTIVE = 10,
};
// The Store's connstate_t has one state fewer than the reference's before CA_LOADING: CL_Input tests 9 where the
// reference tests CA_ACTIVE (10), CL_CreateNewCommands > 7 where it tests > 8 (docs/store-build.md).
enum
{
	STORE_CA_PRIMED = 8,
	STORE_CA_ACTIVE = 9,
};
enum clientMigState_t
{
	CMSTATE_INACTIVE = 0,
	CMSTATE_NEWHOSTCONNECT = 3,
};
struct clientUIActive_t
{
	bool active;
	bool isRunning;
	bool cgameInitialized;
	bool cgameInitCalled;
	clientMigState_t migrationState;  // the reference's CL_GetLocalClientMigrationState (Store 140E1EB94)
	char unknown8[0x54 - 0x8];
	int keyCatchers;
	bool displayHUDWithKeycatchUI;
	connstate_t connectionState;
};
static_assert(__builtin_offsetof(clientUIActive_t, connectionState) == 0x5C, "clientUIActive_t::connectionState");
static_assert(__builtin_offsetof(clientUIActive_t, migrationState) == 0x4, "clientUIActive_t::migrationState");
extern clientUIActive_t clientUIActives[1];
#define KEYCATCH_UI 0x10

extern const dvar_t *cl_bypassMouseInput;

// ui_mp/ui_main_mp.cpp
enum uiMenuCommand_t
{
	UIMENU_NONE = 0,
	UIMENU_SCOREBOARD = 6,
};
uiMenuCommand_t UI_GetActiveMenu(LocalClientNum_t localClientNum);
void UI_MouseEvent(LocalClientNum_t localClientNum, int x, int y);

// PC-only helpers without an original name (Store addresses)
bool sub_1400C42A0(LocalClientNum_t localClientNum);  // a demo is playing and one of its menus is open
void sub_1400C7DA0(int clip);                         // ClipCursor to the window's client area, or none

bool CL_MouseEvent(int x, int y, int dx, int dy);

extern const dvar_t *m_filter;
extern const dvar_t *cl_mouseAccel;
extern const dvar_t *sensitivity;
extern const dvar_t *m_pitch;
extern const dvar_t *m_yaw;
extern const dvar_t *m_forward;
extern const dvar_t *m_side;
extern const dvar_t *cl_freelook;

// aim_assist/aim_assist.h
struct AimInput
{
	float deltaTime;
	float deltaTimeScaled;
	float pitch;
	float pitchAxis;
	float pitchMax;
	float yaw;
	float yawAxis;
	float yawMax;
	float forwardAxis;
	float rightAxis;
	int buttons;
	LocalClientNum_t localClientNum;
};
struct AimOutput
{
	float pitch;
	float yaw;
	float meleeChargeYaw;
	unsigned short meleeChargeEnt;
	unsigned char meleeChargeDist;
};
void AimAssist_UpdateGamePadInput(const AimInput *input, AimOutput *output);

bool CL_Demo_IsPlaying(LocalClientNum_t localClientNum);
int CG_GetAirburstMarkDistance(LocalClientNum_t localClientNum, playerState_s *ps, int buttons,
                               unsigned int *markDistance);
signed char ClampChar(const int i);

void CL_GetMouseMovementWithSensitivity(clientActive_t *cl, float *mx, float *my);
void CL_MouseMove(LocalClientNum_t localClientNum, usercmd_s *cmd, float frametime_base);

// client_mp/cl_input.cpp: the user commands
struct playerState_s;
bool CL_IsFirstActiveLocalClient(LocalClientNum_t localClientNum);
int CL_Demo_IsCapturingScreenshot();
void MSG_SetDefaultUserCmd(playerState_s *ps, usercmd_s *cmd);
usercmd_s CreateCmd(LocalClientNum_t localClientNum);
void CL_CreateNewCommands(LocalClientNum_t localClientNum);
void CL_Input(LocalClientNum_t localClientNum);

// client_mp/partyclient.cpp: a host's party state, sent in parts. The Store build holds 7 parts of 0x4EE bytes (the
// reference 6 of 1264): times at +4, the parts' messages from +0x20, their buffers from +0x1A8.
#include "qcommon/msg.h"
#define PARTYSTATE_MAX_PARTS 7
#define PARTYSTATE_PART_SIZE 0x4EE
struct PartyStateData
{
	int packetCount;
	int unfinishedPartServerTimes[PARTYSTATE_MAX_PARTS];
	msg_t partMsgs[PARTYSTATE_MAX_PARTS];
	unsigned char partMsgBufs[PARTYSTATE_MAX_PARTS][PARTYSTATE_PART_SIZE];
};
static_assert(__builtin_offsetof(PartyStateData, partMsgs) == 0x20, "PartyStateData::partMsgs");
static_assert(__builtin_offsetof(PartyStateData, partMsgBufs) == 0x1A8, "PartyStateData::partMsgBufs");
void PartyClient_PreParsePartyState(PartyStateData *partyStateData, msg_t *msg);
