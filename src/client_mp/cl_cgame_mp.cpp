// client_mp/cl_cgame_mp.cpp: Store view and command state.
#include "client_mp/client_mp.h"

#include "client_demo/cl_demo.h"
#include "qcommon/cmd.h"
#include "qcommon/common.h"
#include "universal/q_shared.h"

#include <stdlib.h>
#include <string.h>

void sub_14001DC20(int offHand);
void CM_LoadMap(const char *mapName, int *checksum);
void CM_LinkWorld();
void Com_LoadWorld(const char *mapName);
void CG_Shutdown(LocalClientNum_t localClientNum);
void CL_InitRenderer();
void CL_StartHunkUsers();
extern const dvar_t *cl_timeBufferSize;

// 82329EA0  client_mp/cl_cgame_mp.cpp:117  Store 1400C6310
void CL_GetScreenDimensions(int *width, int *height, float *aspect)
{
	*width = cls.displayWidth;
	*height = cls.displayHeight;
	*aspect = cls.aspectRatioWindow;
}

// 8232A010  client_mp/cl_cgame_mp.cpp:152  Store 1400C6300
float CL_GetScreenAspectRatioDisplayPixel()
{
	return cls.aspectRatioDisplayPixel;
}

// 8232A020  client_mp/cl_cgame_mp.cpp:158  Store 1400C6750
int CL_GetUserCmd(LocalClientNum_t localClientNum, int cmdNumber, usercmd_s *cmd)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	if (cmdNumber > cl->cmdNumber)
		Com_Error(ERR_DROP, "\x15" "CL_GetUserCmd: %i >= %i", cmdNumber, cl->cmdNumber);

	if (cmdNumber <= (int)((unsigned int)cl->cmdNumber - 128))
		return 0;
	*cmd = cl->cmds[cmdNumber & 127];
	return 1;
}

// 8232A0A0  client_mp/cl_cgame_mp.cpp:184  Store 1400C62D0
int CL_GetCurrentCmdNumber(LocalClientNum_t localClientNum)
{
	return CL_GetLocalClientGlobals(localClientNum)->cmdNumber;
}

// 8232A0C8  client_mp/cl_cgame_mp.cpp:190  Store 1400C62E0
void CL_GetCurrentSnapshotNumber(LocalClientNum_t localClientNum, int *snapshotNumber, int *serverTime)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	*snapshotNumber = cl->snap.messageNum;
	*serverTime = cl->snap.serverTime;
}

// Store-only statistics updated when a snapshot is handed to CGame.
struct clientPingStats_t
{
	unsigned int maximum;
	unsigned int minimum;
	unsigned int total;
	unsigned int count;
	unsigned int spikes;
};
extern clientPingStats_t cl_pingStats;

static inline void CL_RecordSnapshotPing(const clSnapshot_t *snap)
{
	unsigned int ping = snap->ping;
	unsigned int average = cl_pingStats.total / (cl_pingStats.count + 1);
	if ((ping > 500 && snap->messageNum < 300) || ping == 999 || ping == 0)
		return;

	if (ping > cl_pingStats.maximum)
		cl_pingStats.maximum = ping;
	if (ping < cl_pingStats.minimum)
		cl_pingStats.minimum = ping;
	if (average && (int)ping > (int)(average * 2))
		++cl_pingStats.spikes;
	cl_pingStats.total += ping;
	++cl_pingStats.count;
}

// 8232A110  client_mp/cl_cgame_mp.cpp:200  Store 1400C6330
int CL_GetSnapshot(LocalClientNum_t localClientNum, int snapshotNumber, snapshot_s *snapshot)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	if (snapshotNumber > cl->snap.messageNum)
		Com_Error(ERR_DROP, "\x15" "CL_GetSnapshot: snapshotNumber > cl->snapshot.messageNum");
	if ((int)((unsigned int)cl->snap.messageNum - snapshotNumber) >= cl->packetBackupCount)
		return 0;

	const clSnapshot_t *snap = &cl->snapshots[snapshotNumber & cl->packetBackupMask];
	if (!snap->valid)
		return 0;
	if ((int)((unsigned int)cl->parseEntitiesIndex - snap->parseEntitiesIndex) >= cl->parseEntitiesCount)
		return 0;
	if ((int)((unsigned int)cl->parseClientsIndex - snap->parseClientsIndex) >= cl->parseClientsCount)
		return 0;

	snapshot->snapFlags = snap->snapFlags;
	snapshot->serverCommandSequence = snap->serverCommandNum;
	snapshot->ping = snap->ping;
	snapshot->serverTime = snap->serverTime;
	snapshot->ps = snap->ps;
	CL_RecordSnapshotPing(snap);

	snapshot->numEntities = snap->numEntities > 768 ? 768 : snap->numEntities;
	if (snapshot->snapFlags & 8)
	{
		for (int i = 0; i < snapshot->numEntities; ++i)
			snapshot->entities[i] = cls.noDeltaEntities[i];
	}
	else
	{
		for (int i = 0; i < snapshot->numEntities; ++i)
			snapshot->entities[i] = cl->parseEntities[(snap->parseEntitiesIndex + i) % cl->parseEntitiesCount];
	}

	snapshot->numClients = snap->numClients > 18 ? 18 : snap->numClients;
	for (int i = 0; i < snapshot->numClients; ++i)
		snapshot->clients[i] = cl->parseClients[(snap->parseClientsIndex + i) % cl->parseClientsCount];

	if (CL_Demo_IsPlaying(localClientNum) && CL_Demo_IsClipPlaying())
		CL_Demo_AdjustTimeForClipPlayback(localClientNum, snapshot);
	return 1;
}

// 8232A5E8  client_mp/cl_cgame_mp.cpp:337  Store 1400C76F0
void CL_SetUserCmdWeapons(LocalClientNum_t localClientNum, int weapon, int offHand, int alternate)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	sub_14001DC20(offHand);
	cl->cgameUserCmdWeapon = weapon;
	cl->cgameUserCmdOffHand = offHand;
	cl->cgameUserCmdAlternate = alternate != 0;
}

// 8232A630  client_mp/cl_cgame_mp.cpp:350  Store 1400C7500
void CL_SetUserCmdAimValues(LocalClientNum_t localClientNum, const float *kickAngles)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	for (int i = 0; i < 3; ++i)
		cl->cgameKickAngles[i] = kickAngles[i];
}

// 8232A678  client_mp/cl_cgame_mp.cpp:358  Store 1400C7530
void CL_SetUserCmdPlayer(LocalClientNum_t localClientNum, const playerState_s *ps, const float *selectedLocation,
                         float selectedLocationAngle)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	cl->cgamePredictedDataServerTime = cl->serverTime;
	for (int i = 0; i < 3; ++i)
		cl->cgameOrigin[i] = ps->origin[i];
	for (int i = 0; i < 3; ++i)
		cl->cgameVelocity[i] = ps->velocity[i];
	cl->cgameBobCycle = ps->bobCycle;
	cl->cgameMovementDir = ps->movementDir;
	for (int i = 0; i < 3; ++i)
		cl->cgameViewAngles[i] = ps->viewangles[i];
	cl->cgameLocationSelectionInfo = ps->locationSelectionInfo;
	cl->cgameSelectedLocation[0] = selectedLocation[0];
	cl->cgameSelectedLocation[1] = selectedLocation[1];
	cl->cgameSelectedLocationAngle = selectedLocationAngle;
}

// 8232A738  client_mp/cl_cgame_mp.cpp:378  Store 1400C7600
void CL_SetUserCmdVehicle(LocalClientNum_t localClientNum, const PlayerVehicleState *vehicle)
{
	CL_GetLocalClientGlobals(localClientNum)->cgamePlayerVehState = *vehicle;
}

// 8232A7F8  client_mp/cl_cgame_mp.cpp:395  Store 1400C74F0
void CL_SetFOVSensitivityScale(LocalClientNum_t localClientNum, float scale)
{
	CL_GetLocalClientGlobals(localClientNum)->cgameFOVSensitivityScale = scale;
}

// 8232A828  client_mp/cl_cgame_mp.cpp:404  Store 1400C74E0
void CL_SetExtraButtons(LocalClientNum_t localClientNum, int buttons)
{
	CL_GetLocalClientGlobals(localClientNum)->cgameExtraButtons |= buttons;
}

// universal/com_memory.cpp. The copy of gameState is too large for a normal local variable.
class LargeLocal
{
	int startPos;
	int size;

public:
	explicit LargeLocal(int size);
	~LargeLocal();
	void *GetBuf();
};

static inline const char *Cmd_Argv(int arg)
{
	int nesting = cmd_args.nesting;
	return arg < cmd_args.argc[nesting] ? cmd_args.argv[nesting][arg] : "";
}

// 8232CF50  client_mp/cl_cgame_mp.cpp:413  Store 1400C59C0
void CL_ConfigstringModified(LocalClientNum_t localClientNum)
{
	LargeLocal storage(sizeof(gameState_t));
	gameState_t *old = (gameState_t *)storage.GetBuf();
	int index = atoi(Cmd_Argv(1));
	if ((unsigned int)index >= 0xF24)
		Com_Error(ERR_DROP, "\x15" "configstring > MAX_CONFIGSTRINGS");

	const char *value = Cmd_Argv(2);
	const char *current = CL_GetConfigString(index);
	int pos = 0;
	while (current[pos] && current[pos] == value[pos])
		++pos;
	if (current[pos] == value[pos])
	{
		if (CL_GetLocalClientGlobals(localClientNum)->serverId == cls.serverId)
			return;
	}
	else
	{
		gameState_t *state = &cls.gameState;
		*old = *state;
		memset(state->stringOffsets, 0, sizeof(state->stringOffsets));
		state->dataCount = 1;
		for (int i = 0; i < 0xF24; ++i)
		{
			const char *text = i == index ? value : old->stringData + old->stringOffsets[i];
			if (!*text)
				continue;
			int size = (int)strlen(text) + 1;
			if (state->dataCount + size > 0x20000)
				Com_Error(ERR_DROP, "\x15" "MAX_GAMESTATE_CHARS exceeded");
			state->stringOffsets[i] = state->dataCount;
			memcpy(state->stringData + state->dataCount, text, size);
			state->dataCount += size;
		}
	}

	if (index == 3)
		CL_ServerIdChanged(localClientNum);
}

// 8232A860  client_mp/cl_cgame_mp.cpp:549  Store 1400C5920
void CL_CM_LoadMap(const char *mapName)
{
	int checksum;
	CM_LoadMap(mapName, &checksum);
	if (!com_sv_running->current.enabled)
	{
		CM_LinkWorld();
		Com_LoadWorld(mapName);
	}
}

// 8232A8B0  client_mp/cl_cgame_mp.cpp:568  Store 1400C7B80
void CL_ShutdownCGame(LocalClientNum_t localClientNum)
{
	clientUIActive_t *client = &clientUIActives[0];
	if (client->cgameInitCalled)
	{
		CG_Shutdown(localClientNum);
		client->cgameInitialized = false;
		client->cgameInitCalled = false;
	}
}

const char *SEH_StringEd_GetString(const char *reference);
void CL_ConsolePrint(LocalClientNum_t localClientNum, int channel, const char *text, int duration, int width, int flags);

// 8232ABA0  client_mp/cl_cgame_mp.cpp:674  Store 1400C7BC0
void CL_SubtitlePrint(LocalClientNum_t localClientNum, const char *text, int duration, int width)
{
	const char *translated = SEH_StringEd_GetString(text);
	CL_ConsolePrint(localClientNum, 4, translated ? translated : text, duration, width, 0);
}

// 8232AC68  client_mp/cl_cgame_mp.cpp:698  Store 1400C62B0
const char *CL_GetConfigString(int index)
{
	return cls.gameState.stringData + cls.gameState.stringOffsets[index];
}

// 8232B2C0  client_mp/cl_cgame_mp.cpp:838  Store 1400C5960
void CL_CapTurnRate(LocalClientNum_t localClientNum, float pitch, float yaw)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	cl->cgameMaxPitchSpeed = pitch;
	cl->cgameMaxYawSpeed = yaw;
}

// 8232B300  client_mp/cl_cgame_mp.cpp:848  Store 1400C7740
void CL_SetViewAngles(LocalClientNum_t localClientNum, const float *angles)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	for (int i = 0; i < 3; ++i)
		cl->clViewangles[i] = angles[i];
}

// 8232B348  client_mp/cl_cgame_mp.cpp:857  Store 1400C5980
void CL_ClampViewAngle(LocalClientNum_t localClientNum, int axis, float minimum, float maximum)
{
	float &angle = CL_GetLocalClientGlobals(localClientNum)->clViewangles[axis];
	// The Store subtracts before both comparisons. Unordered at the upper test keeps the angle.
	float capped = angle - maximum >= 0.0f ? maximum : angle;
	angle = minimum - angle >= 0.0f ? minimum : capped;
}

// 8232D1C8  client_mp/cl_cgame_mp.cpp:869  Store 1400C7C30
void CL_SyncTimes(LocalClientNum_t localClientNum)
{
	if (clientUIActives[0].connectionState == STORE_CA_ACTIVE)
		CL_FirstSnapshot(localClientNum);
}

// 8232B4F0  client_mp/cl_cgame_mp.cpp:926  Store 1400C7BA0
void CL_StartLoading()
{
	if (CL_AnyLocalClientsRunning())
	{
		CL_InitRenderer();
		CL_StartHunkUsers();
	}
}

// 8232BA28  client_mp/cl_cgame_mp.cpp:1185  Store 1400C6C10
void CL_ResetServerTimeDelta(LocalClientNum_t localClientNum)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	cl->serverTimeDelta = (int)((unsigned int)cl->snapshotTime - cls.realtime);
	cl->serverTimeErrorIndex = 0;
	cl->serverTimeErrorCount = 0;
	cl->serverTimeErrorCumul = 0;
	cl->serverTimeErrorAvg = 0;
	cl->serverTimeErrorPrev = 0;
	cl->serverTimeErrorBookend = 0;

	// The Store keeps two ten-entry buffers, clearing only the current window.
	for (int i = 0; i < cl_timeBufferSize->current.integer; ++i)
	{
		cl->serverTimeError[i] = 0;
		cl->serverTimeError2[i] = 0;
	}
	for (usercmd_s &cmd : cl->cmds)
		cmd.serverTime = 0;
}

extern bool cl_isServerRestarting;
extern bool g_waitingForServer;
void CG_RegisterSounds();
void UI_CloseAll(LocalClientNum_t localClientNum);
void sub_14001DC20(LocalClientNum_t localClientNum, int time);  // CL_Demo_SetTimeDemoBaseTime
void Con_TimeJumped(LocalClientNum_t localClientNum, int time);
int sub_140054890();
void sub_14021DBD0(int index);
unsigned int DB_GetLoadedFlags();
struct XZoneInfo
{
	const char *name;
	int allocFlags;
	int freeFlags;
};
void DB_LoadXAssets(XZoneInfo *zoneInfo, unsigned int zoneCount, int sync);

// 8232BDF0  client_mp/cl_cgame_mp.cpp:1358  Store 1400C61F0
void CL_FirstSnapshot(LocalClientNum_t localClientNum)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	if (cl->snap.snapFlags & 2)
		return;

	CG_RegisterSounds();
	cl_isServerRestarting = false;
	g_waitingForServer = false;
	clientUIActives[localClientNum].connectionState = (connstate_t)STORE_CA_ACTIVE;
	UI_CloseAll(localClientNum);
	cl->serverTime = cl->snap.serverTime;
	cl->snapshotTime = cl->snap.serverTime;
	CL_ResetServerTimeDelta(localClientNum);
	sub_14001DC20(localClientNum, cl->snap.serverTime);
	Con_TimeJumped(localClientNum, cl->serverTime);
	sub_14021DBD0(sub_140054890());

	// CL_FreeLoadMemory inlined here on the Store build.
	if (DB_GetLoadedFlags() & 8)
	{
		XZoneInfo zone = { nullptr, 0, 0x18 };
		DB_LoadXAssets(&zone, 1, 0);
	}
}

// The two Store time adjustment paths report positive and negative errors separately.
struct clientTimeStats_t
{
	int algorithm;
	unsigned int positiveTotal;
	unsigned int positiveCount;
	int largest;
	unsigned int negativeTotal;
	unsigned int negativeCount;
	int smallest;
};
extern clientTimeStats_t cl_timeStats;
extern const dvar_t *cl_timescale_slowdown_divisorBookend;
extern const dvar_t *cl_timescale_slowdown_divisorNeg;
extern const dvar_t *cl_timescale_slowdown_divisorPos;
extern const dvar_t *cl_timescale_speedup_divisorBookend;
extern const dvar_t *cl_timescale_speedup_divisorNeg;
extern const dvar_t *cl_timescale_speedup_divisorPos;
extern const dvar_t *cl_penaltyThresholdNeg;
extern const dvar_t *cl_adjTimeDeltaCalcAlgorithmMW2;

void Con_TimeNudged(LocalClientNum_t localClientNum, int time);
void Com_ResetFrametime();
int CL_Demo_ReadDemoMessage(LocalClientNum_t localClientNum);
void CL_Demo_WriteClipCommandsWhenPaused(LocalClientNum_t localClientNum);

// All three clocks wrap at 32 bits. Differences are compared as signed values.
static inline int CL_TimeDiff(int time, int start)
{
	return (int)((unsigned int)time - start);
}

static inline void CL_RecordTimeAdjustment(LocalClientNum_t localClientNum, int oldDelta)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	if (cl->serverTimeDelta != oldDelta)
		Con_TimeNudged(localClientNum, CL_TimeDiff(cl->serverTimeDelta, oldDelta));
	if (localClientNum != LOCAL_CLIENT_0)
		return;

	cl_timeStats.algorithm = cl_adjTimeDeltaCalcAlgorithmMW2->current.integer;
	int error = (int)((unsigned int)cl->snap.serverTime - cl->serverTimeDelta - cls.realtime);
	if (error < 0)
	{
		cl_timeStats.negativeTotal += error;
		++cl_timeStats.negativeCount;
		if (error < cl_timeStats.smallest)
			cl_timeStats.smallest = error;
	}
	else
	{
		cl_timeStats.positiveTotal += error;
		++cl_timeStats.positiveCount;
		if (error > cl_timeStats.largest)
			cl_timeStats.largest = error;
	}
}

// 8232BAA8  client_mp/cl_cgame_mp.cpp:1221  Store 1400C56A0
void CL_AdjustTimeDelta(LocalClientNum_t localClientNum)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	cl->newSnapshots = 0;
	if (CL_Demo_IsPlaying(localClientNum))
		return;

	int oldDelta = cl->serverTimeDelta;
	int error = 0x7FFFFFFF;
	for (int i = 0; i < cl_timeBufferSize->current.integer; ++i)
	{
		if (cl->serverTimeError[i] < error)
			error = cl->serverTimeError[i];
	}

	// The Store selects two limits before clamping the correction in 1/500 ms units.
	int speedup, slowdown;
	if (cl->serverTimeErrorBookend)
	{
		speedup = cl_timescale_speedup_divisorBookend->current.integer;
		slowdown = cl_timescale_slowdown_divisorBookend->current.integer;
	}
	else if (cl->serverTimeErrorAvg < cl_penaltyThresholdNeg->current.integer)
	{
		speedup = cl_timescale_speedup_divisorNeg->current.integer;
		slowdown = cl_timescale_slowdown_divisorNeg->current.integer;
	}
	else
	{
		speedup = cl_timescale_speedup_divisorPos->current.integer;
		slowdown = cl_timescale_slowdown_divisorPos->current.integer;
	}

	int fraction = (int)((float)(int)((unsigned int)error * 1000) * cls.frametime_base);
	int maximum = (500 / speedup) * cls.frametime;
	int minimum = (-500 / slowdown) * cls.frametime;
	if (fraction > maximum)
		fraction = maximum;
	if (fraction < minimum)
		fraction = minimum;

	fraction += cl->serverTimeErrorCumul;
	int adjustment = fraction / 500;
	cl->serverTimeErrorCumul = fraction % 500;
	if (adjustment < 0)
	{
		// A negative correction must leave room for at least one millisecond of progress.
		int limit = (int)((unsigned int)cl->serverTime - cls.realtime - oldDelta + 1);
		if (limit > 0)
			limit = 0;
		if (adjustment < limit)
			adjustment = limit;
	}

	cl->serverTimeDelta = (int)((unsigned int)oldDelta + adjustment);
	for (int i = 0; i < cl_timeBufferSize->current.integer; ++i)
		cl->serverTimeError[i] = CL_TimeDiff(cl->serverTimeError[i], adjustment);
	CL_RecordTimeAdjustment(localClientNum, oldDelta);
}

// The alternative algorithm is inlined in CL_SetCGameTime on the Store build.
static inline void CL_AdjustTimeDeltaMW2(LocalClientNum_t localClientNum)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	int oldDelta = cl->serverTimeDelta;
	int now = (int)((unsigned int)oldDelta + cls.realtime);
	if (now >= cl->oldServerTime)
		cl->oldServerTime = now;
	cl->serverTime = cl->oldServerTime;
	if (now >= CL_TimeDiff(cl->snap.serverTime, 8))
		cl->extrapolatedSnapshot = 1;
	if (!cl->newSnapshots)
		return;

	cl->newSnapshots = 0;
	unsigned int elapsed = (unsigned int)cl->snap.serverTime - cl->previousSnapshotTime;
	int target = (int)((unsigned int)cl->snap.serverTime - cls.realtime - elapsed - 16);
	int error = CL_TimeDiff(target, oldDelta);
	if (error <= 0)
		error = CL_TimeDiff(0, error);
	else if (elapsed <= 500)
		error = CL_TimeDiff(error, elapsed);

	if (error > 500)
	{
		cl->serverTimeDelta = (int)((unsigned int)cl->snap.serverTime - cls.realtime - 16);
		cl->oldServerTime = cl->serverTime = cl->snap.serverTime;
	}
	else if (error > 100)
	{
		cl->serverTimeDelta = (int)((unsigned int)oldDelta + target) >> 1;
	}
	else if (com_timescaleValue == 1.0f)
	{
		if (cl->extrapolatedSnapshot)
		{
			cl->extrapolatedSnapshot = 0;
			cl->serverTimeDelta = CL_TimeDiff(oldDelta, 2);
		}
		else if (oldDelta < target)
			++cl->serverTimeDelta;
		else if (oldDelta > target)
			--cl->serverTimeDelta;
	}

	CL_RecordTimeAdjustment(localClientNum, oldDelta);
}

// 8232BEE8  client_mp/cl_cgame_mp.cpp:1418  Store 1400C7110
void CL_SetCGameTime(LocalClientNum_t localClientNum)
{
	clientActive_t *cl = CL_GetLocalClientGlobals(localClientNum);
	if (clientUIActives[0].connectionState < 5)
		return;

	if (clientUIActives[0].connectionState != STORE_CA_ACTIVE)
	{
		if (CL_Demo_IsPlaying(localClientNum) && !CL_Demo_IsCompleted())
		{
			const connstate_t &state = clientUIActives[localClientNum].connectionState;
			while (state >= 5 && state < STORE_CA_PRIMED)
				CL_Demo_ReadDemoMessage(localClientNum);
			Com_ResetFrametime();
			CL_Demo_ReadDemoMessage(localClientNum);
		}
		if (clientUIActives[0].connectionState != STORE_CA_PRIMED || !cl->newSnapshots)
			return;
		cl->newSnapshots = 0;
		CL_FirstSnapshot(localClientNum);
		if (clientUIActives[0].connectionState != STORE_CA_ACTIVE)
			return;
	}

	if (!cl->snap.valid)
		Com_Error(ERR_DROP, "\x15" "CL_SetCGameTime: !cl->snap.valid");
	if (sv_paused->current.integer && cl_paused->current.integer && com_sv_running->current.enabled)
		return;

	if (cl->snap.serverTime < cl->oldFrameServerTime)
	{
		if (!I_stricmp(cls.servername, "localhost"))
			CL_FirstSnapshot(localClientNum);
		else
			Com_Error(ERR_DROP, "\x15" "cl->snap.serverTime < cl->oldFrameServerTime");
	}
	cl->oldFrameServerTime = cl->snap.serverTime;

	if (CL_Demo_IsPlaying(localClientNum))
	{
		if (CL_Demo_IsPaused() || CL_Demo_IsCompleted())
		{
			if (CL_Demo_IsClipRecording())
				CL_Demo_WriteClipCommandsWhenPaused(localClientNum);
			cls.realtime = (int)((unsigned int)cl->serverTime - cl->serverTimeDelta - 5);
			return;
		}
		if ((CL_Demo_IsClipPlaying() || CL_Demo_IsClipPreviewRunning()) && CL_Demo_GetClipPausedState())
		{
			CL_Demo_ReadDemoMessage(localClientNum);
			if (CL_Demo_GetJumpTimeFlag())
				CL_Demo_ReadDemoMessage(localClientNum);
			cls.realtime = (int)((unsigned int)cl->serverTime - cl->serverTimeDelta - 5);
			return;
		}
	}

	if (cl_adjTimeDeltaCalcAlgorithmMW2->current.integer)
	{
		CL_AdjustTimeDeltaMW2(localClientNum);
	}
	else
	{
		CL_AdjustTimeDelta(localClientNum);
		cl->serverTime = (int)((unsigned int)cl->serverTimeDelta + cls.realtime);
	}

	if (CL_Demo_IsPlaying(localClientNum))
	{
		sub_14001DC20(localClientNum);  // CL_Demo_UpdateTimeDemo
		while (!CL_Demo_IsCompleted())
		{
			if (cl->serverTime < cl->snap.serverTime && !CL_Demo_ShouldReadMultipleNonDeltaSnapshots(localClientNum))
				break;
			if (!CL_Demo_ReadDemoMessage(localClientNum))
				break;
		}
	}
}

// 8232C1E8  client_mp/cl_cgame_mp.cpp:1574  Store 1400C7100
void CL_SetADS(LocalClientNum_t localClientNum, bool usingAds)
{
	CL_GetLocalClientGlobals(localClientNum)->usingAds = usingAds;
}

void CG_ArchiveState(LocalClientNum_t localClientNum, MemoryFile *memFile);
void AimAssist_ArchiveState(LocalClientNum_t localClientNum, MemoryFile *memFile);
void RB_Query_Archive(MemoryFile *memFile);
void FX_Archive(LocalClientNum_t localClientNum, MemoryFile *memFile);
void Glass_Archive(MemoryFile *memFile);
void R_ArchiveFogState(MemoryFile *memFile);
void VehicleCl_Archive(LocalClientNum_t localClientNum, MemoryFile *memFile);

// 8232C398  client_mp/cl_cgame_mp.cpp:1595  Store 1400C58C0
void CL_ArchiveClientStateMP(LocalClientNum_t localClientNum, MemoryFile *memFile)
{
	CG_ArchiveState(localClientNum, memFile);
	AimAssist_ArchiveState(localClientNum, memFile);
	RB_Query_Archive(memFile);
	FX_Archive(localClientNum, memFile);
	Glass_Archive(memFile);
	R_ArchiveFogState(memFile);
	VehicleCl_Archive(localClientNum, memFile);
}

// 8232C570  client_mp/cl_cgame_mp.cpp:1686  Store 1400C6A10
int CL_IsCgameInitialized(LocalClientNum_t localClientNum)
{
	return clientUIActives[0].cgameInitialized;
}
