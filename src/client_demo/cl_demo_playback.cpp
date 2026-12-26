// client_demo/cl_demo_playback.cpp: Store playback, clip and camera state.
#include "client_demo/cl_demo.h"

#include <stdlib.h>
#include <string.h>

#include "cgame_mp/cg_local_mp.h"
#include "universal/q_shared.h"
#include "xanim/dobj.h"

unsigned int Sys_Milliseconds();

// 827D28E8  client_demo/cl_demo_playback.cpp:156  Store 1400BA3F0
void CL_Demo_DeallocatePlaybackMemory()
{
	s_clientDemoPlayback = nullptr;
}

// 827D2940  client_demo/cl_demo_playback.cpp:189  Store 1400C0820
void CL_Demo_SetPlayingFlag(ClientDemoPlayingFlag flag)
{
	s_clientDemoPlayingFlag = flag;
}

// 827D29C0  client_demo/cl_demo_playback.cpp:203  Store 1400BCB60
ClientDemoPlayingFlag CL_Demo_GetPlayingFlag()
{
	return s_clientDemoPlayingFlag;
}

// 827D29D0  client_demo/cl_demo_playback.cpp:215  Store 1400BA210
void CL_Demo_CancelRendering(bool cancel)
{
	s_clientDemoCancelRendering = cancel;
}

// 827D29E0  client_demo/cl_demo_playback.cpp:227  Store 1400BD990
bool CL_Demo_IsRenderingCancelled()
{
	return s_clientDemoCancelRendering;
}

// 827D2AA8  client_demo/cl_demo_playback.cpp:262  Store 1400C13B0
void CL_Demo_TagPlayer(clientDemoTaggedPlayers_t *tagged, int index)
{
	if (index >= 0)
	{
		tagged->playerIndex[tagged->count] = index;
		++tagged->count;
	}
}

// 827D2AE8  client_demo/cl_demo_playback.cpp:280  Store 1400BD960
bool CL_Demo_IsPlayerTagged(LocalClientNum_t, clientDemoTaggedPlayers_t *tagged, int index)
{
	for (int i = 0; i < tagged->count; ++i)
		if (tagged->playerIndex[i] == index)
			return true;
	return false;
}

// All Store demo timestamps use 32-bit differences, including across clock wrap.
static inline int CL_Demo_ShiftTime(int time, int oldBase, int newBase)
{
	return (int)((unsigned int)time - oldBase + newBase);
}

// 827D9940  client_demo/cl_demo_playback.cpp:1064  Store 1400B9740
void CL_Demo_AdjustFxTimeInternal(int *birthTime, int *decayStart, int *decayDuration)
{
	if (!*birthTime)
		return;

	int segmentStart = s_clientDemoPlayback->clipServerTimeAtSegmentStart;
	int birth = CL_Demo_ShiftTime(*birthTime, s_clientDemoPlayback->originalFilmTime, 0);
	int decay = (int)((unsigned int)birth + *decayStart);
	int end = (int)((unsigned int)decay + *decayDuration);
	if (end <= 0)
	{
		*birthTime = segmentStart;
		*decayStart = 0;
		*decayDuration = 0;
	}
	else if (decay <= 0)
	{
		*birthTime = segmentStart;
		*decayStart = 0;
		*decayDuration = end;
	}
	else if (birth <= 0)
	{
		*birthTime = segmentStart;
		*decayStart = decay;
	}
	else
	{
		*birthTime = (int)((unsigned int)segmentStart + birth);
	}
}

// 827D9A20  client_demo/cl_demo_playback.cpp:1110  Inlined in both Store HUD passes.
static inline void CL_Demo_AdjustTimeInternal(int *startTime, int *duration)
{
	if (!*startTime)
		return;
	int start = CL_Demo_ShiftTime(*startTime, s_clientDemoPlayback->originalFilmTime, 0);
	int segmentStart = s_clientDemoPlayback->clipServerTimeAtSegmentStart;
	int end = (int)((unsigned int)start + *duration);
	if (end <= 0)
	{
		*startTime = 0;
		*duration = 0;
	}
	else if (start <= 0)
	{
		*startTime = segmentStart;
		*duration = end;
	}
	else
	{
		*startTime = (int)((unsigned int)segmentStart + start);
	}
}

// 827D9AC8  client_demo/cl_demo_playback.cpp:1148  Store 1400B9DB0
void CL_Demo_AdjustTimeForPlayerStateHudElement(int serverTime, int clipTime, int index, hudelem_s *elem)
{
	(void)index;
	int film = s_clientDemoPlayback->originalFilmTime;
	int segment = s_clientDemoPlayback->clipServerTimeAtSegmentStart;
	switch (elem->type)
	{
	case HE_TYPE_TEXT:
	case HE_TYPE_VALUE:
		CL_Demo_AdjustFxTimeInternal(&elem->fxBirthTime, &elem->fxDecayStartTime, &elem->fxDecayDuration);
		CL_Demo_AdjustTimeInternal(&elem->fadeStartTime, &elem->fadeTime);
		if (elem->type == HE_TYPE_VALUE)
			CL_Demo_AdjustTimeInternal(&elem->fontScaleStartTime, &elem->fontScaleTime);
		break;
	case HE_TYPE_MATERIAL:
		CL_Demo_AdjustTimeInternal(&elem->fadeStartTime, &elem->fadeTime);
		if (elem->scaleStartTime)
		{
			int end = (int)((unsigned int)elem->scaleTime + elem->scaleStartTime);
			if (CL_Demo_ShiftTime(elem->scaleStartTime, film, 0) >= segment)
				elem->scaleStartTime = CL_Demo_ShiftTime(elem->scaleStartTime, film, segment);
			else if (serverTime < end)
				elem->scaleStartTime = CL_Demo_ShiftTime(elem->scaleStartTime, serverTime, clipTime);
			else if (CL_Demo_ShiftTime(end, film, 0) >= segment)
			{
				elem->scaleStartTime = segment;
				elem->scaleTime = CL_Demo_ShiftTime(elem->scaleTime, film, segment);
			}
		}
		break;
	case HE_TYPE_TIMER_DOWN:
		CL_Demo_AdjustTimeInternal(&elem->fadeStartTime, &elem->fadeTime);
		[[fallthrough]];
	case HE_TYPE_TENTHS_TIMER_DOWN:
		if (elem->time && CL_Demo_ShiftTime(elem->time, film, 0) >= 0)
			elem->time = CL_Demo_ShiftTime(elem->time, film, segment);
		break;
	default:
		break;
	}
}

// 827DA190  client_demo/cl_demo_playback.cpp:1368  Store 1400B9A80
void CL_Demo_AdjustTimeForPlayerState(int serverTime, int clipTime, playerState_s *ps)
{
	for (int i = 0; i < 31; ++i)
		CL_Demo_AdjustTimeForPlayerStateHudElement(serverTime, clipTime, i, &ps->hud.archival[i]);
	for (int i = 0; i < 31; ++i)
		CL_Demo_AdjustTimeForPlayerStateHudElement(serverTime, clipTime, i, &ps->hud.current[i]);

	if (ps->shellshockTime)
	{
		int time = CL_Demo_ShiftTime(ps->shellshockTime, serverTime, clipTime);
		ps->shellshockTime = time < 0 ? 0 : time;
	}
}

struct XAnim_s;
struct XAnimTree
{
	XAnim_s *anims;
};
DObj *Com_GetClientDObj(int handle, LocalClientNum_t localClientNum);
XAnimTree *XAnimCreateSimpleTree(const char *name);
void DObjSetTree(DObj *obj, XAnimTree *tree);
bool XAnimIsLooped(const XAnim_s *anims, unsigned int index);

static inline void CL_Demo_AdjustTrajectoryTime(int serverTime, int clipTime, trajectory_t *tr)
{
	if (!tr->trTime)
		return;
	int time = CL_Demo_ShiftTime(tr->trTime, serverTime, clipTime);
	if (time >= 0)
	{
		tr->trTime = time;
		return;
	}

	int remaining = CL_Demo_ShiftTime(tr->trDuration, serverTime, tr->trTime);
	if (remaining < 0)
	{
		tr->trTime = 0;
		return;
	}

	// Preserve the intermediate float divide and multiply, which can lose a millisecond.
	int elapsed = CL_Demo_ShiftTime(serverTime, tr->trTime, 0);
	float fraction = (float)elapsed / (float)(int)((unsigned int)remaining + elapsed);
	tr->trTime = CL_Demo_ShiftTime(clipTime, (int)(fraction * (float)tr->trDuration), 0);
}

// 827DA230  client_demo/cl_demo_playback.cpp:1409  Store 1400B9880
void CL_Demo_AdjustTimeForEntityState(LocalClientNum_t localClientNum, int serverTime, int clipTime, entityState_s *es)
{
	int film = s_clientDemoPlayback->originalFilmTime;
	int segment = s_clientDemoPlayback->clipServerTimeAtSegmentStart;
	if (es->time2 > 0)
	{
		int time = CL_Demo_ShiftTime(es->time2, serverTime, clipTime);
		es->time2 = time < 0 ? 0 : time;
	}

	CL_Demo_AdjustTrajectoryTime(serverTime, clipTime, &es->lerp.pos);
	CL_Demo_AdjustTrajectoryTime(serverTime, clipTime, &es->lerp.apos);
	if (es->eType == 0 || es->eType == 0x61 || es->eType == 4)
	{
		int time = CL_Demo_ShiftTime(es->lerp.u.data[0], serverTime, clipTime);
		es->lerp.u.data[0] = time < 0 ? 0 : time;
	}
	else if (es->eType == 1)
	{
		int start = CL_Demo_ShiftTime(es->lerp.u.player.lastSpawnTime, film, 0);
		es->lerp.u.player.lastSpawnTime = start < 0 ? 0 : (int)((unsigned int)start + segment);
	}
	else if (es->eType == 6 && es->lerp.u.scriptMover.animTime)
	{
		int &animTime = es->lerp.u.scriptMover.animTime;
		int start = CL_Demo_ShiftTime(animTime, film, 0);
		if (start < 0)
		{
			DObj *obj = Com_GetClientDObj(es->number, localClientNum);
			if (obj)
			{
				if (!obj->tree)
				{
					const char *name = CL_GetConfigString(es->lerp.u.scriptMover.animIndex + 0xE61);
					DObjSetTree(obj, XAnimCreateSimpleTree(name));
				}
				if (!XAnimIsLooped(obj->tree->anims, 1))
					animTime = 0;
			}
		}
		else
		{
			animTime = (int)((unsigned int)start + segment);
		}
		if (animTime > clipTime)
			animTime = clipTime;
	}
}

// 827DA538  client_demo/cl_demo_playback.cpp:1566  Store 1400B97C0
void CL_Demo_AdjustTimeForClipPlayback(LocalClientNum_t localClientNum, snapshot_s *snapshot)
{
	int serverTime = snapshot->serverTime;
	int offset = s_clientDemoPlayback->clipTimeOffset;
	snapshot->serverTime = offset < 0 ? s_clientDemoPlayback->clipServerTime : CL_Demo_ShiftTime(serverTime, offset, 0);

	// The Store may offset the snapshot itself, but the individual timestamps still use clipServerTime.
	CL_Demo_AdjustTimeForPlayerState(serverTime, s_clientDemoPlayback->clipServerTime, &snapshot->ps);
	for (int i = 0; i < snapshot->numEntities; ++i)
		CL_Demo_AdjustTimeForEntityState(localClientNum, serverTime, s_clientDemoPlayback->clipServerTime,
		                                &snapshot->entities[i]);
}

// 827D2DA8  client_demo/cl_demo_playback.cpp:1599  Store 1400BD950
bool CL_Demo_IsPlaybackMemoryAllocated()
{
	return s_clientDemoPlayback != nullptr;
}

// 827D2DC0  client_demo/cl_demo_playback.cpp:1611  Store 1400BCB50
clientDemoPlayback_t *CL_Demo_GetPlaybackData()
{
	return s_clientDemoPlayback;
}

// 827D2E20  client_demo/cl_demo_playback.cpp:1624  Store 1400BCB40
unsigned char *CL_Demo_GetPersistentDataBufferForDemo()
{
	return s_clientDemoPlayback->persistentDataBuffer;
}

// 827DA640  client_demo/cl_demo_playback.cpp:1638  Store 1400C0A70
bool CL_Demo_ShouldReadMultipleNonDeltaSnapshots(LocalClientNum_t localClientNum)
{
	return s_clientDemoPlayback && s_clientDemoPlayback->readMultipleNonDeltaSnapshots
	       && CL_GetLocalClientGlobals(localClientNum)->snap.deltaNum < 0;
}

// 827D2EA0  client_demo/cl_demo_playback.cpp:1672  Store 1400BD920
bool CL_Demo_IsPaused()
{
	return s_clientDemoPlayback && cl_demo_pause->current.enabled && !s_clientDemoPlayback->overridePause;
}

// 827D2F10  client_demo/cl_demo_playback.cpp:1687  Store 1400C0800
void CL_Demo_SetCompleted(bool completed)
{
	if (s_clientDemoPlayback)
		s_clientDemoPlayback->completed = completed;
}

// 827D2F50  client_demo/cl_demo_playback.cpp:1702  Store 1400BD830
bool CL_Demo_IsCompleted()
{
	return s_clientDemoPlayback && s_clientDemoPlayback->completed;
}

// 827D2F98  client_demo/cl_demo_playback.cpp:1717  Store 1400BD9C0
bool CL_Demo_IsShutdownInProgress()
{
	return s_clientDemoPlayback && s_clientDemoPlayback->shutdownInProgress;
}

// 827D3058  client_demo/cl_demo_playback.cpp:1749  Store 1400BCB70
float CL_Demo_GetTimeScale()
{
	return s_clientDemoPlayback ? s_clientDemoPlayback->timeScale : 1.0f;
}

// 827D3140  client_demo/cl_demo_playback.cpp:1794  Store 1400C07E0
void CL_Demo_SetClipModified(bool modified)
{
	if (s_clientDemoPlayback)
		s_clientDemoPlayback->clipModified = modified;
}

// 827D3188  client_demo/cl_demo_playback.cpp:1809  Store 1400BD7A0
bool CL_Demo_IsClipModified()
{
	return s_clientDemoPlayback && s_clientDemoPlayback->clipModified && CL_Demo_GetSegmentCount() > 0;
}

// 827DA708  client_demo/cl_demo_playback.cpp:1824  Store 1400C1540
// Recording alone advances even while paused. Clip playback also checks pause and completion.
void CL_Demo_UpdateClipTime(int msec)
{
	if (!CL_Demo_IsClipRecording() && !CL_Demo_IsClipPlaying())
		return;
	if (CL_Demo_IsClipPlaying() && (CL_Demo_IsPaused() || CL_Demo_IsCompleted()))
		return;
	s_clientDemoPlayback->clipTime = (int)((unsigned int)s_clientDemoPlayback->clipTime + msec);
}

// 827D31F8  client_demo/cl_demo_playback.cpp:1845  Store 1400BC7D0
int CL_Demo_GetClipTime()
{
	return s_clientDemoPlayback ? s_clientDemoPlayback->clipTime : 0;
}

// 827D3248  client_demo/cl_demo_playback.cpp:1860  Store 1400BD810
bool CL_Demo_IsClipRecording()
{
	return s_clientDemoPlayback && s_clientDemoPlayback->clipState == 1;
}

// 827D3298  client_demo/cl_demo_playback.cpp:1875  Store 1400BD7D0
bool CL_Demo_IsClipPlaying()
{
	return s_clientDemoPlayback && cl_demoHeaderIsClip;
}

// 827DA7C0  client_demo/cl_demo_playback.cpp:1896  Store 1400BC7A0
bool CL_Demo_GetClipPausedState()
{
	return (CL_Demo_IsClipPlaying() || CL_Demo_IsClipPreviewRunning()) && s_clientDemoPlayback->clipPausedState;
}

// 827DA860  client_demo/cl_demo_playback.cpp:1914  Store 1400BDA50
bool CL_Demo_IsTimeStopped()
{
	return CL_Demo_IsPaused() || CL_Demo_IsCompleted() || CL_Demo_GetClipPausedState();
}

// 827D32F0  client_demo/cl_demo_playback.cpp:1926  Store 1400C0810
void CL_Demo_SetJumpTimeFlag(bool jump)
{
	if (s_clientDemoPlayback)
		s_clientDemoPlayback->jumpTimeFlag = jump;
}

// 827D3330  client_demo/cl_demo_playback.cpp:1941  Store 1400BC7F0
bool CL_Demo_GetJumpTimeFlag()
{
	return s_clientDemoPlayback && s_clientDemoPlayback->jumpTimeFlag;
}

// 827D3378  client_demo/cl_demo_playback.cpp:1956  Store 1400BD7F0
bool CL_Demo_IsClipPreviewRunning()
{
	return s_clientDemoPlayback && s_clientDemoPlayback->clipState == 3;
}

// 827D33C0  client_demo/cl_demo_playback.cpp:1968  Store 1400BA1F0
void CL_Demo_CancelPreview()
{
	if (s_clientDemoPlayback)
		s_clientDemoPlayback->cancelPreview = true;
}

// 827DA8D0  client_demo/cl_demo_playback.cpp:1983  Store 1400BD9E0
bool CL_Demo_IsThirdPersonCamera(LocalClientNum_t localClientNum)
{
	return CL_Demo_IsFollowCamera(localClientNum) || CL_Demo_IsFreeCamera(localClientNum);
}

// 827D3400  client_demo/cl_demo_playback.cpp:1995  Store 1400BD8A0
bool CL_Demo_IsFollowCamera(LocalClientNum_t localClientNum)
{
	return CL_Demo_IsPlaying(localClientNum) && s_clientDemoPlayback && !cgArray[0].inKillCam
	       && s_clientDemoPlayback->cameraMode == 1;
}

// 827D34A0  client_demo/cl_demo_playback.cpp:2020  Store 1400BD8E0
bool CL_Demo_IsFreeCamera(LocalClientNum_t localClientNum)
{
	return CL_Demo_IsPlaying(localClientNum) && s_clientDemoPlayback && !cgArray[0].inKillCam
	       && s_clientDemoPlayback->cameraMode == 2;
}

// 827D3540  client_demo/cl_demo_playback.cpp:2045  Store 1400BD790
int CL_Demo_IsCapturingScreenshot()
{
	return cgArray[0].hiResShotMode;
}

// 827D3568  client_demo/cl_demo_playback.cpp:2069  Store 1400BD9A0
int CL_Demo_IsRenderingMovie(LocalClientNum_t localClientNum)
{
	return CL_Demo_IsPlaying(localClientNum) && cl_demoRenderingMovie;
}

// 827D37B0  client_demo/cl_demo_playback.cpp:2249  Store 1400BA140
bool CL_Demo_CameraModeChanged()
{
	return s_clientDemoPlayback && s_clientDemoPlayback->cameraModeChanged;
}

// 827D3800  client_demo/cl_demo_playback.cpp:2264  Store 1400BA220
void CL_Demo_ClearCameraModeChanged()
{
	if (s_clientDemoPlayback)
		s_clientDemoPlayback->cameraModeChanged = false;
}

// 827D3890  client_demo/cl_demo_playback.cpp:2296  Store 1400BD850
bool CL_Demo_IsDemoHudHidden()
{
	if (!s_clientDemoPlayback || CL_Demo_IsClipPreviewRunning() || CL_Demo_IsRenderingMovie(LOCAL_CLIENT_0))
		return true;
	return s_clientDemoPlayback->hideDemoHud;
}

// 827D4200  client_demo/cl_demo_playback.cpp:2860  Store 1400B9710
void CL_Demo_ActivateTransitionScreen(int transition)
{
	clientDemoPlayback_t *playback = s_clientDemoPlayback;
	if (playback && transition)
		playback->transitionScreenTime = Sys_Milliseconds();
}

// 827D4808  client_demo/cl_demo_playback.cpp:3302  Store 1400BCB10
int CL_Demo_GetKeyFrameTime(int index)
{
	return s_clientDemoPlayback ? s_clientDemoPlayback->keyFrame[index].keyframeSnapshotTime : -1;
}

extern const char *demoCodInfoTimeDvars[];
char *va(const char *format, ...);

// 827D4EF8  client_demo/cl_demo_playback.cpp:3556  Store 1400BC5E0
const char *CL_Demo_GetAdjustedTimeForCodInfoDvar(const char *dvarName, const char *value)
{
	if (!CL_Demo_IsClipPlaying())
		return value;

	int film = s_clientDemoPlayback->originalFilmTime;
	int segment = s_clientDemoPlayback->clipServerTimeAtSegmentStart;
	int time = atoi(value);
	if (time > 0)
	{
		for (int i = 0; demoCodInfoTimeDvars[i]; ++i)
		{
			if (!I_stricmp(demoCodInfoTimeDvars[i], dvarName))
				return va("%d", CL_Demo_ShiftTime(time, film, segment));
		}
	}
	return value;
}

// 827D5038  client_demo/cl_demo_playback.cpp:3606  Store 1400BC6A0
int CL_Demo_GetAdjustedTimeForConfigString(int index, int time)
{
	if (!CL_Demo_IsClipPlaying() || time <= 0 || index != 15)
		return time;
	int adjusted = (int)((unsigned int)s_clientDemoPlayback->clipServerTimeAtSegmentStart
	                     - s_clientDemoPlayback->originalFilmTime + time);
	return adjusted > 0 ? adjusted : 0;
}

// 827D5808  client_demo/cl_demo_playback.cpp:3936  Store 1400C2690
void CL_Demo_WriteToClipRecordMemory(const void *data, int size, int)
{
	clientDemoPlayback_t *playback = s_clientDemoPlayback;
	memcpy(playback->clipRecordBuf + playback->clipRecordBufIndex, data, size);
	playback->clipRecordBufIndex += size;
}

// 827D6B20  client_demo/cl_demo_playback.cpp:4771  Store 1400C2810
// The Store requires eight bytes of capacity even though the block occupies seven.
int CL_Demo_WriteTransitionClipCommandBlockToBuffer(int transition, unsigned char *buffer, int size)
{
	if (size < 8)
		return 0;
	buffer[0] = 4;
	buffer[1] = 8;
	memcpy(buffer + 2, &transition, sizeof(transition));
	buffer[6] = 9;
	return 7;
}
