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

// The Store build's playersKb: 30 buttons a client (600 bytes); the indices used in cl_input.cpp.
enum
{
	KB_LEFT = 0,
	KB_RIGHT = 1,
	KB_FORWARD = 2,
	KB_BACK = 3,
	KB_LOOKUP = 4,
	KB_LOOKDOWN = 5,
	KB_MOVELEFT = 6,
	KB_MOVERIGHT = 7,
	KB_STRAFE = 8,
	KB_SPEED = 9,
	KB_UP = 10,
	KB_DOWN = 11,
	KB_ANYUP = 12,
	KB_MLOOK = 13,
	KB_ATTACK = 14,  // no spectator button slots here in the Store build
	KB_BREATH = 15,
	KB_ZOOM = 16,
	KB_FRAG = 17,
	KB_OFFHANDSECONDARY = 18,
	KB_MELEE = 19,
	KB_ACTIVATE = 20,
	KB_RELOAD = 21,
	KB_USE_RELOAD = 22,
	KB_PRONE = 23,
	KB_CROUCH = 24,
	KB_THROW = 25,
	KB_SPRINT = 26,
	KB_TALK = 29,  // +talk: push to talk (IN_IsTalkKeyHeld)
	NUM_BUTTONS = 30,
};
extern kbutton_t playersKb[1][NUM_BUTTONS];

bool IN_IsTalkKeyHeld();

enum StanceState
{
	CL_STANCE_STAND = 0,
	CL_STANCE_CROUCH = 1,
	CL_STANCE_PRONE = 2,
};

enum he_type_t
{
	HE_TYPE_FREE = 0,
	HE_TYPE_TEXT = 1,
	HE_TYPE_VALUE = 2,
	HE_TYPE_MATERIAL = 4,
	HE_TYPE_TIMER_DOWN = 5,
	HE_TYPE_TENTHS_TIMER_DOWN = 8,
	HE_TYPE_COUNT = 14,
};

// The timing fields used by CL_Demo_AdjustTimeForPlayerStateHudElement.
struct hudelem_s
{
	he_type_t type;
	char unknown4[0x1C - 4];
	int fontScaleStartTime;
	int fontScaleTime;
	char unknown24[0x38 - 0x24];
	int fadeStartTime;
	int fadeTime;
	char unknown40[0x58 - 0x40];
	int scaleStartTime;
	int scaleTime;
	char unknown60[0x78 - 0x60];
	int time;
	char unknown7C[0x90 - 0x7C];
	int fxBirthTime;
	int fxLetterTime;
	int fxDecayStartTime;
	int fxDecayDuration;
	int soundID;
	int flags;
};
static_assert(sizeof(hudelem_s) == 0xA8, "hudelem_s");

// CL_GetSnapshot copies the complete Store player state (0x330C bytes), including both HUD lists.
// CG_InterpolatePlayerState (1400A1D40) blends origin and velocity from the same structure.
struct playerState_s
{
	int commandTime;  // the newest user command's serverTime once predicted
	int pm_type;      // 0 normal, 1 normal linked, 2 noclip, 3 ufo, 6 intermission
	int pm_time;
	int pm_flags;     // PM_UpdateViewAngles (140034930) tests 1 prone, 4 mantling, 8 on a ladder and 0x80000
	char unknown10[0x18 - 0x10];
	int bobCycle;
	float origin[3];
	float velocity[3];
	char unknown34[0x60 - 0x34];
	float delta_angles[3];
	char unknown6C[0xF4 - 0x6C];
	int movementDir;
	int linkFlags;  // 0x203800: the view rides a turret or vehicle (CalcViewValues 140074E60)
	char unknownFC[0x158 - 0xFC];
	float viewangles[3];
	char unknown164[0x208 - 0x164];
	int locationSelectionInfo;
	char unknown20C[0x57C - 0x20C];
	int shellshockTime;
	char unknown580[0xA38 - 0x580];
	struct
	{
		hudelem_s current[31];
		hudelem_s archival[31];
	} hud;
	char unknown32E8[0x330C - 0x32E8];
};
static_assert(sizeof(playerState_s) == 0x330C, "playerState_s (Store)");
static_assert(__builtin_offsetof(playerState_s, hud.archival) == 0x1E90, "playerState_s::hud.archival");
static_assert(__builtin_offsetof(playerState_s, locationSelectionInfo) == 0x208, "playerState_s::locationSelectionInfo");

struct trajectory_t
{
	int trType;
	int trTime;
	int trDuration;
	float trBase[3];
	float trDelta[3];
};

struct LerpEntityState
{
	int eFlags;
	trajectory_t pos;
	trajectory_t apos;
	union
	{
		int data[7];
		struct
		{
			char unknown0[0x14];
			int lastSpawnTime;
		} player;
		struct
		{
			int entToTakeMarksFrom;
			int xModelIndex;
			int animIndex;
			int animTime;
		} scriptMover;
	} u;
};

struct entityState_s
{
	int number;
	int eType;
	LerpEntityState lerp;
	int staticState;
	int time2;
	char unknown78[0x100 - 0x78];
};
static_assert(sizeof(entityState_s) == 0x100, "entityState_s");
static_assert(__builtin_offsetof(entityState_s, lerp.u.scriptMover.animTime) == 0x60, "entityState_s script mover");

struct clientState_s
{
	char unknown0[0xAC];
};

// The engine keeps clSnapshot_t in a 16-entry ring. CL_GetSnapshot expands a valid entry for the client game.
struct clSnapshot_t
{
	playerState_s ps;
	int valid;
	int snapFlags;
	int serverTime;
	int messageNum;
	int deltaNum;
	int ping;
	int cmdNum;
	int numEntities;
	int numClients;
	int parseEntitiesIndex;
	int parseClientsIndex;
	int serverCommandNum;
};
static_assert(sizeof(clSnapshot_t) == 0x333C, "clSnapshot_t (Store)");

struct snapshot_s
{
	playerState_s ps;
	int snapFlags;
	int ping;
	int serverTime;  // CG_SetFrameInterpolation (140092050) reads +0x3314 of both snapshots
	int numEntities;
	int numClients;
	entityState_s entities[768];
	clientState_s clients[18];
	int serverCommandSequence;
};
static_assert(__builtin_offsetof(snapshot_s, serverTime) == 0x3314, "snapshot_s::serverTime");
static_assert(__builtin_offsetof(snapshot_s, serverCommandSequence) == 0x33F38, "snapshot_s::serverCommandSequence");

struct PlayerVehicleState
{
	int entity;
	int flags;
	float origin[3];
	float angles[3];
	float velocity[3];
	float angVelocity[3];
	float tilt[2];
	float tiltVelocity[2];
};
static_assert(sizeof(PlayerVehicleState) == 0x48, "PlayerVehicleState");
#define PMF_ON_LADDER_OR_FROZEN 0x800  // CL_MouseMove ignores the mouse while it's set (outside demo playback)

struct ClientArchiveData
{
	int serverTime;
	float origin[3];
	float velocity[3];
	int bobCycle;
	int movementDir;
	float viewangles[3];
	int locationSelectionInfo;
	float selectedLocation[2];
	float selectedLocationAngle;
	PlayerVehicleState playerVehStateClientArchive;
};
static_assert(sizeof(ClientArchiveData) == 0x88, "ClientArchiveData");

struct outPacket_t
{
	int p_cmdNumber;
	int p_serverTime;
	int p_realtime;
};

// The Store aligns the snapshot at +8, uses ten time samples and embeds the snapshot and parse rings.
struct clientActive_t
{
	bool usingAds;
	int timeoutcount;
	clSnapshot_t snap;
	int snapshotTime;  // Store clock used by CL_ResetServerTimeDelta, distinct from snap.serverTime
	int previousSnapshotTime;
	int oldServerTime;
	int extrapolatedSnapshot;
	char unknown3354[0x3358 - 0x3354];
	int serverTime;       // the client's game time: the usercmds' and cg.time's (CL_SetCGameTime sets 140E220C8)
	int oldFrameServerTime;
	int serverTimeDelta;  // serverTime - cls.realtime as CL_SetCGameTime keeps it (140E220D0)
	int newSnapshots;
	int serverId;
	int serverTimeErrorIndex;
	int serverTimeErrorCount;
	int serverTimeErrorCumul;
	int serverTimeErrorAvg;
	int serverTimeErrorPrev;
	int serverTimeErrorBookend;  // selects the Store bookend divisors
	int serverTimeError[10];
	int serverTimeError2[10];
	char mapname[64];
	int mapcrc;
	int parseEntitiesIndex;
	int parseClientsIndex;
	int mouseDx[2];
	int mouseDy[2];
	int mouseIndex;
	bool stanceHeld;
	StanceState stance;
	StanceState stancePosition;
	int stanceTime;
	int cgameUserCmdWeapon;
	int cgameUserCmdOffHand;
	int cgameUserCmdAlternate;
	float cgameFOVSensitivityScale;
	float cgameMaxPitchSpeed;
	float cgameMaxYawSpeed;
	float cgameKickAngles[3];
	float cgameOrigin[3];
	float cgameVelocity[3];
	float cgameViewAngles[3];
	int cgameLocationSelectionInfo;
	float cgameSelectedLocation[2];
	float cgameSelectedLocationAngle;
	PlayerVehicleState cgamePlayerVehState;
	int cgameBobCycle;
	int cgameMovementDir;
	int cgameExtraButtons;
	int cgamePredictedDataServerTime;
	float clViewangles[3];
	usercmd_s cmds[128];  // CL_CreateNewCommands writes cmds[cmdNumber & 0x7F]; CL_GetUserCmd (1400C6750) reads them
	int cmdNumber;
	ClientArchiveData clientArchive[256];
	int clientArchiveIndex;
	int packetBackupCount;
	int packetBackupMask;
	int parseEntitiesCount;
	int parseClientsCount;
	outPacket_t outPackets[16];
	clSnapshot_t snapshots[16];
	entityState_s parseEntities[0x2580];
	clientState_s parseClients[0x120];
};
static_assert(__builtin_offsetof(clientActive_t, packetBackupCount) == 0xD308, "clientActive_t::packetBackupCount");
static_assert(__builtin_offsetof(clientActive_t, snapshots) == 0xD3D8, "clientActive_t::snapshots");
static_assert(__builtin_offsetof(clientActive_t, parseEntities) == 0x40798, "clientActive_t::parseEntities");
static_assert(__builtin_offsetof(clientActive_t, parseClients) == 0x298798, "clientActive_t::parseClients");
static_assert(__builtin_offsetof(clientActive_t, snap.ps) == 0x8, "clientActive_t::snap.ps (Store layout)");
static_assert(__builtin_offsetof(clientActive_t, snap.deltaNum) == 0x3324, "clientActive_t::snap.deltaNum");
static_assert(__builtin_offsetof(clientActive_t, serverTime) == 0x3358, "clientActive_t::serverTime (Store 140E220C8)");
static_assert(__builtin_offsetof(clientActive_t, serverTimeError) == 0x3384, "clientActive_t::serverTimeError");
static_assert(__builtin_offsetof(clientActive_t, cgamePlayerVehState) == 0x349C, "clientActive_t::cgamePlayerVehState");
static_assert(__builtin_offsetof(clientActive_t, mouseDx) == 0x3420, "clientActive_t::mouseDx (Store layout)");
static_assert(__builtin_offsetof(clientActive_t, mouseIndex) == 0x3430, "clientActive_t::mouseIndex (Store layout)");
static_assert(__builtin_offsetof(clientActive_t, stanceHeld) == 0x3434, "clientActive_t::stanceHeld");
static_assert(__builtin_offsetof(clientActive_t, cgameUserCmdWeapon) == 0x3444, "clientActive_t::cgameUserCmdWeapon");
static_assert(__builtin_offsetof(clientActive_t, cgameKickAngles) == 0x345C, "clientActive_t::cgameKickAngles");
static_assert(__builtin_offsetof(clientActive_t, cgameExtraButtons) == 0x34EC, "clientActive_t::cgameExtraButtons");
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

struct gameState_t
{
	int stringOffsets[0xF24];
	char stringData[0x20000];
	int dataCount;
};
static_assert(__builtin_offsetof(gameState_t, stringData) == 0x3C90, "gameState_t::stringData");

struct clientStatic_t
{
	int quit;
	int hunkUsersStarted;
	char servername[256];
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
	char unknown1A4[4];
	float aspectRatioWindow;
	char unknown1AC[4];
	float aspectRatioDisplayPixel;
	char unknown1B4[0x40D6C - 0x1B4];
	int serverId;
	gameState_t gameState;
	clSnapshot_t noDeltaSnapshot;
	int nextNoDeltaEntity;
	entityState_s noDeltaEntities[1024];
};
static_assert(__builtin_offsetof(clientStatic_t, noDeltaEntities) == 0x67D44, "clientStatic_t::noDeltaEntities");
static_assert(__builtin_offsetof(clientStatic_t, gameState) == 0x40D70, "clientStatic_t::gameState (Store 141169A80)");
static_assert(__builtin_offsetof(clientStatic_t, aspectRatioDisplayPixel) == 0x1B0, "clientStatic_t::vidConfig");
static_assert(__builtin_offsetof(clientStatic_t, displayWidth) == 0x188, "clientStatic_t::vidConfig (Store layout)");
static_assert(__builtin_offsetof(clientStatic_t, windowWidth) == 0x19C, "clientStatic_t::vidConfig (Store layout)");
static_assert(__builtin_offsetof(clientStatic_t, frametime) == 0x118, "clientStatic_t::frametime (Store layout)");
static_assert(__builtin_offsetof(clientStatic_t, realtime) == 0x120, "clientStatic_t::realtime (Store 141128E30)");
static_assert(__builtin_offsetof(clientStatic_t, gpuSyncedPrevFrame) == 0x124, "clientStatic_t::gpuSyncedPrevFrame");
static_assert(__builtin_offsetof(clientStatic_t, rendererStarted) == 0x108, "clientStatic_t::rendererStarted (Store)");
static_assert(__builtin_offsetof(clientStatic_t, consoleFont) == 0x178, "clientStatic_t::consoleFont (Store layout)");
extern clientStatic_t cls;

void CL_SyncGpu(int (*workCallback)(unsigned long long deadlineTsc));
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
	char unknown60[0x1E0 - 0x60];
};
static_assert(sizeof(clientUIActive_t) == 0x1E0, "clientUIActive_t (Store stride)");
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

extern const dvar_t *cl_yawspeed;
extern const dvar_t *cl_pitchspeed;
extern const dvar_t *cl_anglespeedkey;
extern const dvar_t *cg_mapLocationSelectionCursorSpeed;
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
bool IN_IsTempStanceKeyActive(LocalClientNum_t localClientNum);
void IN_KeyDown(kbutton_t *button, int key, unsigned int time);
void IN_KeyUp(kbutton_t *button, int key, unsigned int time);
float CL_KeyState(kbutton_t *button);
void CL_SetStance(LocalClientNum_t localClientNum, StanceState stance);
void CL_KeyMove(LocalClientNum_t localClientNum, usercmd_s *cmd);
void CL_CmdButtons(LocalClientNum_t localClientNum, usercmd_s *cmd);
void CL_FinishMove(LocalClientNum_t localClientNum, usercmd_s *cmd);
bool LocationSelectionInput(LocalClientNum_t localClientNum, usercmd_s *cmd);
void CL_RemoteControlMove(LocalClientNum_t localClientNum, usercmd_s *cmd);
void CL_ClampViewAngle(LocalClientNum_t localClientNum, int axis, float minimum, float maximum);
void CL_CreateNewCommands(LocalClientNum_t localClientNum);
void CL_CreateCmdsDuringConnection(LocalClientNum_t localClientNum);
void CL_CreateCmdsNoActiveFrame(LocalClientNum_t localClientNum);
void CL_ClearKeys(LocalClientNum_t localClientNum);
void CL_Input(LocalClientNum_t localClientNum);

// client_mp/cl_cgame_mp.cpp
void CL_GetScreenDimensions(int *width, int *height, float *aspect);
float CL_GetScreenAspectRatioDisplayPixel();
int CL_GetUserCmd(LocalClientNum_t localClientNum, int cmdNumber, usercmd_s *cmd);
int CL_GetCurrentCmdNumber(LocalClientNum_t localClientNum);
void CL_GetCurrentSnapshotNumber(LocalClientNum_t localClientNum, int *snapshotNumber, int *serverTime);
int CL_GetSnapshot(LocalClientNum_t localClientNum, int snapshotNumber, snapshot_s *snapshot);
void CL_SetUserCmdWeapons(LocalClientNum_t localClientNum, int weapon, int offHand, int alternate);
void CL_SetUserCmdAimValues(LocalClientNum_t localClientNum, const float *kickAngles);
void CL_SetUserCmdPlayer(LocalClientNum_t localClientNum, const playerState_s *ps, const float *selectedLocation,
                         float selectedLocationAngle);
void CL_SetUserCmdVehicle(LocalClientNum_t localClientNum, const PlayerVehicleState *vehicle);
void CL_SetFOVSensitivityScale(LocalClientNum_t localClientNum, float scale);
void CL_SetExtraButtons(LocalClientNum_t localClientNum, int buttons);
void CL_ConfigstringModified(LocalClientNum_t localClientNum);
void CL_ServerIdChanged(LocalClientNum_t localClientNum);
void CL_CM_LoadMap(const char *mapName);
void CL_ShutdownCGame(LocalClientNum_t localClientNum);
const char *CL_GetConfigString(int index);
void CL_CapTurnRate(LocalClientNum_t localClientNum, float pitch, float yaw);
void CL_SetViewAngles(LocalClientNum_t localClientNum, const float *angles);
void CL_SyncTimes(LocalClientNum_t localClientNum);
void CL_FirstSnapshot(LocalClientNum_t localClientNum);
void CL_AdjustTimeDelta(LocalClientNum_t localClientNum);
void CL_SetCGameTime(LocalClientNum_t localClientNum);
void CL_SubtitlePrint(LocalClientNum_t localClientNum, const char *text, int duration, int width);
struct MemoryFile;
void CL_ArchiveClientStateMP(LocalClientNum_t localClientNum, MemoryFile *memFile);
void CL_StartLoading();
void CL_ResetServerTimeDelta(LocalClientNum_t localClientNum);
void CL_SetADS(LocalClientNum_t localClientNum, bool usingAds);
int CL_IsCgameInitialized(LocalClientNum_t localClientNum);
bool CL_AnyLocalClientsRunning();
bool CL_AnyLocalClientStateActive();
int CL_IsLocalClientDisconnected(LocalClientNum_t localClientNum);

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
