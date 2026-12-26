// client_demo: Store playback fields used by the control, timing and camera routines.
#pragma once

#include "client_mp/client_mp.h"

enum clientDemoExeModeType
{
	CLIENT_DEMO_EXE_MODE_SHIP = 5,
};

enum ClientDemoPlayingFlag
{
	CLIENT_DEMO_PLAYING_FLAG_NONE,
	CLIENT_DEMO_PLAYING_FLAG_REGULAR,
	CLIENT_DEMO_PLAYING_FLAG_RENDER,
	CLIENT_DEMO_PLAYING_FLAG_COUNT,
};

struct clientDemoTaggedPlayers_t
{
	int count;
	int playerIndex[30];
};

struct clientDemoKeyFrame_t
{
	int keyframeBufferStart;
	int demoFileOffset;
	int keyframeSnapshotTime;
	char unknownC[0x30 - 0xC];
};
static_assert(sizeof(clientDemoKeyFrame_t) == 0x30, "clientDemoKeyFrame_t");

// The persistent data and keyframes line up with the reference. Later fields move by different amounts in
// the Store build. Keep the intervening regions opaque until the Store code establishes their layouts.
struct clientDemoPlayback_t
{
	LocalClientNum_t localClientNum;
	unsigned int maxMemoryUsed;
	bool completed;
	bool shutdownInProgress;
	bool overridePause;
	bool firstFrameEventsProcessed;
	bool jumpTimeFlag;
	char unknownD[0x1C - 0xD];
	float timeScale;
	bool hideDemoHud;
	char unknown21[0x4C - 0x21];
	unsigned char persistentDataBuffer[12284];
	char unknown3048[0x203048 - 0x3048];
	clientDemoKeyFrame_t keyFrame[250];
	char unknown205F28[0x31E270 - 0x205F28];
	int clipState;
	bool clipModified;
	int transitionScreenTime;
	unsigned char clipRecordBuf[0x200000];
	int clipRecordBufIndex;
	char unknown51E280[0x51E544 - 0x51E280];
	int clipTime;
	int clipServerTime;
	int prevSnapServerTime;
	int clipTimeOffset;  // Store only, negative when using clipServerTime directly
	int originalFilmTime;
	int clipServerTimeAtSegmentStart;
	char unknown51E55C[0x51E979 - 0x51E55C];
	bool readMultipleNonDeltaSnapshots;
	char unknown51E97A[0x51E9B8 - 0x51E97A];
	bool clipPausedState;
	char unknown51E9B9[0x5BF070 - 0x51E9B9];
	int segmentCount;
	char unknown5BF074[0x5BF07C - 0x5BF074];
	bool cancelPreview;
	char unknown5BF07D[0x5F10EC - 0x5BF07D];
	int cameraMode;
	bool cameraModeChanged;
};
static_assert(__builtin_offsetof(clientDemoPlayback_t, jumpTimeFlag) == 0xC, "jumpTimeFlag");
static_assert(__builtin_offsetof(clientDemoPlayback_t, persistentDataBuffer) == 0x4C, "persistentDataBuffer");
static_assert(__builtin_offsetof(clientDemoPlayback_t, keyFrame[0].keyframeSnapshotTime) == 0x203050, "keyframe time");
static_assert(__builtin_offsetof(clientDemoPlayback_t, clipState) == 0x31E270, "clipState");
static_assert(__builtin_offsetof(clientDemoPlayback_t, clipRecordBufIndex) == 0x51E27C, "clipRecordBufIndex");
static_assert(__builtin_offsetof(clientDemoPlayback_t, clipTime) == 0x51E544, "clipTime");
static_assert(__builtin_offsetof(clientDemoPlayback_t, clipPausedState) == 0x51E9B8, "clipPausedState");
static_assert(__builtin_offsetof(clientDemoPlayback_t, segmentCount) == 0x5BF070, "segmentCount");
static_assert(__builtin_offsetof(clientDemoPlayback_t, cameraMode) == 0x5F10EC, "cameraMode");

extern clientDemoPlayback_t *s_clientDemoPlayback;
extern ClientDemoPlayingFlag s_clientDemoPlayingFlag;
extern bool s_clientDemoCancelRendering;
extern const dvar_t *cl_demo_render_fps;
extern const dvar_t *cl_demo_pause;

// Fields in the single Store client's connection, exposed individually until the containing layout is known.
extern int cl_demoState;
extern bool cl_demoHeaderIsClip;
extern bool cl_demoRenderingMovie;

clientDemoExeModeType CL_Demo_GetExeModeType();
void CL_Demo_SetDemoState(LocalClientNum_t localClientNum, int state);
bool CL_Demo_IsIdle(LocalClientNum_t localClientNum);
bool CL_Demo_IsRecording(LocalClientNum_t localClientNum);
int CL_Demo_GetMaxFps();

void CL_Demo_DeallocatePlaybackMemory();
void CL_Demo_SetPlayingFlag(ClientDemoPlayingFlag flag);
ClientDemoPlayingFlag CL_Demo_GetPlayingFlag();
void CL_Demo_CancelRendering(bool cancel);
bool CL_Demo_IsRenderingCancelled();
void CL_Demo_TagPlayer(clientDemoTaggedPlayers_t *tagged, int index);
bool CL_Demo_IsPlayerTagged(LocalClientNum_t localClientNum, clientDemoTaggedPlayers_t *tagged, int index);
void CL_Demo_AdjustFxTimeInternal(int *birthTime, int *decayStart, int *decayDuration);
void CL_Demo_AdjustTimeForPlayerStateHudElement(int serverTime, int clipTime, int index, hudelem_s *elem);
void CL_Demo_AdjustTimeForPlayerState(int serverTime, int clipTime, playerState_s *ps);
void CL_Demo_AdjustTimeForEntityState(LocalClientNum_t localClientNum, int serverTime, int clipTime, entityState_s *es);
void CL_Demo_AdjustTimeForClipPlayback(LocalClientNum_t localClientNum, snapshot_s *snapshot);
bool CL_Demo_IsPlaybackMemoryAllocated();
clientDemoPlayback_t *CL_Demo_GetPlaybackData();
unsigned char *CL_Demo_GetPersistentDataBufferForDemo();
bool CL_Demo_ShouldReadMultipleNonDeltaSnapshots(LocalClientNum_t localClientNum);
bool CL_Demo_IsPaused();
void CL_Demo_SetCompleted(bool completed);
bool CL_Demo_IsCompleted();
bool CL_Demo_IsShutdownInProgress();
float CL_Demo_GetTimeScale();
void CL_Demo_SetClipModified(bool modified);
bool CL_Demo_IsClipModified();
void CL_Demo_UpdateClipTime(int msec);
int CL_Demo_GetClipTime();
bool CL_Demo_IsClipRecording();
bool CL_Demo_IsClipPlaying();
bool CL_Demo_GetClipPausedState();
bool CL_Demo_IsTimeStopped();
void CL_Demo_SetJumpTimeFlag(bool jump);
bool CL_Demo_GetJumpTimeFlag();
bool CL_Demo_IsClipPreviewRunning();
void CL_Demo_CancelPreview();
bool CL_Demo_IsThirdPersonCamera(LocalClientNum_t localClientNum);
bool CL_Demo_IsFollowCamera(LocalClientNum_t localClientNum);
bool CL_Demo_IsFreeCamera(LocalClientNum_t localClientNum);
int CL_Demo_IsRenderingMovie(LocalClientNum_t localClientNum);
bool CL_Demo_CameraModeChanged();
void CL_Demo_ClearCameraModeChanged();
bool CL_Demo_IsDemoHudHidden();
void CL_Demo_ActivateTransitionScreen(int transition);
int CL_Demo_GetKeyFrameTime(int index);
int CL_Demo_GetAdjustedTimeForConfigString(int index, int time);
void CL_Demo_WriteToClipRecordMemory(const void *data, int size, int file);
int CL_Demo_WriteTransitionClipCommandBlockToBuffer(int transition, unsigned char *buffer, int size);
int CL_Demo_GetSegmentCount();
