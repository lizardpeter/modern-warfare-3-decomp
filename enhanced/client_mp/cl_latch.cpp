// enhanced/client_mp/cl_latch.cpp: the late latch's main-thread side (P0049; docs/vulkan.md, "The late latch"): what the
// mouse does to the view, whether a scene's camera may be turned after the fact, and the wider view it is then culled with.
// From black-ops-2-decomp's P0165.
//
// The render thread or the GPU then turns the scene's camera by the counts that came after the ones CL_MouseMove took. The
// next frame's CL_MouseMove takes those as always and turns the player's view by them, so the latch only shows early what the
// next frame shows anyway: nothing the player does is decided by it.
#include <math.h>
#include <string.h>

#include "EffectsCore/fx_system.h"
#include "cgame_mp/cg_local_mp.h"
#include "client_mp/client_mp.h"
#include "enhanced/camera_latch.h"
#include "enhanced/raw_input.h"
#include "gfx_d3d/rb_backend.h"
#include "universal/com_math.h"

static const float DEGREES = 0.017453292f;
static const float PITCH_LIMIT = 85.0f;  // PM_UpdateViewAngles'
// How far the latch may turn: at least this, more the faster the view turned this frame.
static const float LEAST_TURN = 1.5f * DEGREES;

// ---- what the mouse does to the view --------------------------------------------------------------------------------
static struct
{
	bool goesToView;     // IN_Frame gave its counts to the game
	bool fresh;          // this frame's CL_MouseMove has said what follows
	bool follows;
	int baseX, baseY;    // the totals that are in the view angles
	float yawPerCount, pitchPerCount;
	float turn;
} s_mouse;

void CameraLatch_MouseGoesToView(bool goes)
{
	s_mouse.goesToView = goes;
}

void CameraLatch_MouseTurned(bool follows, float yawPerCount, float pitchPerCount, float turn)
{
	s_mouse.fresh = true;
	s_mouse.follows = follows;
	IN_TakenMouseTotals(&s_mouse.baseX, &s_mouse.baseY);
	s_mouse.yawPerCount = yawPerCount;
	s_mouse.pitchPerCount = pitchPerCount;
	s_mouse.turn = turn;
}

void CameraLatch_MouseHeld()
{
	s_mouse.fresh = true;
}

static int TestMode()
{
	return r_lateLatchTest ? r_lateLatchTest->current.integer : 0;
}

// Whether the view is the predicted player's and nothing but the pitch limit keeps it from turning with the mouse: not
// frozen, dead, linked, prone (the body follows only so far and so fast), mantling, on a ladder, on a turret or in a vehicle,
// and not another player's or a demo's (then the state isn't predicted to the newest command).
static bool ViewTurnsFreely()
{
	const cg_predictedPlayerState *ps = &cgArray[0].predictedPlayerState;
	clientActive_t *cl = CL_GetLocalClientGlobals(LOCAL_CLIENT_0);
	const usercmd_s *newest = &cl->cmds[cl->cmdNumber & 0x7F];
	return ps->commandTime == newest->serverTime && !(newest->buttons & 0x100000)
		&& (ps->pm_type == 0 || ps->pm_type == 2 || ps->pm_type == 3)
		&& !(ps->pm_flags & (0x80000 | PMF_ON_LADDER_OR_FROZEN | 8 | 4 | 1)) && !(ps->linkFlags & 0x203800)
		&& !cgArray[0].renderingThirdPerson && !CL_Demo_IsPlaying(LOCAL_CLIENT_0);
}

static float WrapAngle(float degrees)
{
	return degrees - 360.0f * floorf(degrees * (1.0f / 360.0f) + 0.5f);
}

// CameraLatch_NewestAngles, and how far past its limit the mouse has taken the pitch: a command at the next tick takes that
// back (PM_UpdateViewAngles moves delta_angles), and until then the mouse has it to come back over first.
static bool NewestAngles(float angles[2], float *past)
{
	// null too when the game draws with Direct3D, which nothing here is to change
	if (!r_lateLatch || !ViewTurnsFreely())
		return false;
	const cg_predictedPlayerState *ps = &cgArray[0].predictedPlayerState;
	const clientActive_t *cl = CL_GetLocalClientGlobals(LOCAL_CLIENT_0);
	const bool test = TestMode() == 2;
	const float pitch = WrapAngle(cl->clViewangles[0] + ps->delta_angles[0]) + (test ? r_lateLatchTestPitch->current.value : 0.0f);
	angles[0] = CameraLatch_Clamp(pitch, -PITCH_LIMIT, PITCH_LIMIT);
	*past = pitch - angles[0];
	angles[1] = WrapAngle(cl->clViewangles[1] + ps->delta_angles[1] + (test ? r_lateLatchTestYaw->current.value : 0.0f));
	return true;
}

bool CameraLatch_NewestAngles(float angles[2])
{
	float past;
	return NewestAngles(angles, &past);
}

// ---- the scene -------------------------------------------------------------------------------------------------------
// A frame's scene, kept until the render thread has drawn it: one for each GfxBackEndData there is.
static struct
{
	const GfxBackEndData *data;
	CameraLatchMode mode;
	CameraLatchParams params;
} s_scenes[4];

// The engine's plain projection: the latch's arithmetic is for that one only.
static bool IsSceneProjection(const float m[4][4])
{
	return m[0][0] > 0.0f && m[1][1] > 0.0f && m[2][3] == 1.0f && m[0][1] == 0.0f && m[0][2] == 0.0f && m[0][3] == 0.0f
		&& m[1][0] == 0.0f && m[1][2] == 0.0f && m[1][3] == 0.0f && m[2][0] == 0.0f && m[2][1] == 0.0f
		&& m[3][0] == 0.0f && m[3][1] == 0.0f && m[3][3] == 0.0f;
}

// Whether the scene is seen through the eyes the mouse turns: within 12 degrees of where the player looks (kicks and sway
// move it a little).
static bool SeenByPlayer(const GfxViewParms *viewParms, const float angles[2])
{
	const float pitch = angles[0] * DEGREES, yaw = angles[1] * DEGREES;
	const float level = cosf(pitch);
	const float forward[3] = {level * cosf(yaw), level * sinf(yaw), -sinf(pitch)};
	const float *axis = viewParms->camera.axis[0];
	return forward[0] * axis[0] + forward[1] * axis[1] + forward[2] * axis[2] > 0.978f;
}

static CameraLatchMode SceneMode(const GfxViewParms *viewParms, const GfxViewParms *culledWith, float angles[2], float *past)
{
	const bool fresh = s_mouse.fresh;
	s_mouse.fresh = false;  // a scene drawn again without new input is the one before, not one to turn further
	const int mode = r_lateLatch ? r_lateLatch->current.integer : 0;
	if (mode != CAMERA_LATCH_CPU && mode != CAMERA_LATCH_GPU)
		return CAMERA_LATCH_OFF;
	const bool mouse = fresh && s_mouse.follows && s_mouse.goesToView;
	// (r_lockPvs culls with a view kept from before; the high resolution screenshot draws a scene many times, in parts)
	if ((!mouse && TestMode() != 1) || viewParms != culledWith || data_1444324F0 || !VkLatch_Available()
		|| !IsSceneProjection(viewParms->projectionMatrix) || !NewestAngles(angles, past) || !SeenByPlayer(viewParms, angles))
		return CAMERA_LATCH_OFF;
	return (CameraLatchMode)mode;
}

// How far a frame's camera may turn after it: what is culled has to allow for it.
static float MostTurn()
{
	if (TestMode() == 1)
		return CAMERA_LATCH_MAX_TURN;
	return CameraLatch_Clamp(LEAST_TURN + 2.0f * s_mouse.turn, LEAST_TURN, CAMERA_LATCH_MAX_TURN);
}

static void SetUp(CameraLatchParams *p, const float axis[3][3])  // forward, left, up
{
	p->up[0] = -axis[1][2];
	p->up[1] = axis[2][2];
	p->up[2] = axis[0][2];
}

const GfxViewParms *CameraLatch_BeginScene(const GfxBackEndData *data, const GfxViewParms *viewParms, const GfxViewParms *culledWith)
{
	float angles[2], past = 0.0f;
	const CameraLatchMode mode = SceneMode(viewParms, culledWith, angles, &past);
	unsigned int index = 0;
	while (index < 4 && s_scenes[index].data && s_scenes[index].data != data)
		index++;
	if (index == 4)
		return culledWith;  // CameraLatch_SceneParams doesn't find it either
	s_scenes[index].data = data;
	s_scenes[index].mode = mode;
	if (mode == CAMERA_LATCH_OFF)
		return culledWith;
	CameraLatchParams *p = &s_scenes[index].params;
	memset(p, 0, sizeof(*p));
	SetUp(p, viewParms->camera.axis);
	p->maxTurn = MostTurn();
	if (TestMode() == 1)
	{
		p->addYaw = r_lateLatchTestYaw->current.value * DEGREES;
		p->addPitch = r_lateLatchTestPitch->current.value * DEGREES;
	}
	else
	{
		p->baseX = s_mouse.baseX;
		p->baseY = s_mouse.baseY;
		p->yawPerCount = s_mouse.yawPerCount;
		p->pitchPerCount = s_mouse.pitchPerCount;
		p->addPitch = past * DEGREES;
	}
	p->minPitch = CameraLatch_Clamp((-PITCH_LIMIT - angles[0]) * DEGREES, -CAMERA_LATCH_MAX_TURN, 0.0f);
	p->maxPitch = CameraLatch_Clamp((PITCH_LIMIT - angles[0]) * DEGREES, 0.0f, CAMERA_LATCH_MAX_TURN);
	p->scaleX = viewParms->projectionMatrix[0][0];
	p->scaleY = viewParms->projectionMatrix[1][1];
	p->depthScale = viewParms->projectionMatrix[2][2];
	// The view to cull with. The culling's workers may read it until the frame is handed over, and the next scene comes after
	// that, so one is enough. Only its projection is wider: what is fitted to the camera itself (the sun's shadow maps) stays.
	static GfxViewParms s_wide;
	s_wide = *viewParms;
	CameraLatch_WidenedScales(p, &s_wide.projectionMatrix[0][0], &s_wide.projectionMatrix[1][1]);
	MatrixMultiply44(s_wide.viewMatrix, s_wide.projectionMatrix, s_wide.viewProjectionMatrix);
	// as R_SetupViewProjectionMatrices (Store 1401F9920's end): from clip space to the world, the eye's place added
	float inverse[4][4];
	float move[4][4] = {{1.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
	memcpy(move[3], s_wide.camera.origin, sizeof(s_wide.camera.origin));
	MatrixInverse44(s_wide.viewProjectionMatrix, inverse);
	MatrixMultiply44(inverse, move, s_wide.inverseViewProjectionMatrix);
	return &s_wide;
}

CameraLatchMode CameraLatch_SceneParams(const GfxBackEndData *data, CameraLatchParams *params)
{
	for (const auto &scene : s_scenes)
	{
		if (scene.data != data)
			continue;
		*params = scene.params;
		return scene.mode;
	}
	return CAMERA_LATCH_OFF;
}

// For the call to R_GenerateSortedDrawSurfs (Store 1401F86E0) in R_RenderScene (Store 1401F9460; a call hook,
// tools/runtime_link.py CALL_HOOKS), which gives the view the scene is culled with and the one it is drawn with.
extern "C" void Enhanced_GenerateSortedDrawSurfs(int localClientNum, int viewInfoIndex, void *sceneParms,
	const GfxViewParms *viewParmsDpvs, const GfxViewParms *viewParmsDraw)
{
	R_GenerateSortedDrawSurfs(localClientNum, viewInfoIndex, sceneParms,
		CameraLatch_BeginScene(data_144440B80, viewParmsDraw, viewParmsDpvs), viewParmsDraw);
}

// ---- the effects -----------------------------------------------------------------------------------------------------
// For FX_Update2's call to FX_SetupCamera (Store 140148D0E; a call hook): the effects are culled one by one with planes of
// their own, which have to be as wide as the scene's.
extern "C" void Enhanced_FX_SetupCamera(const void *refdef, const RefdefView *view, float zfar, int thermal, FxCamera *camera)
{
	RefdefView wide = *view;
	if (r_lateLatch && r_lateLatch->current.integer != CAMERA_LATCH_OFF && VkLatch_Available() && view->tanHalfFovX > 0.0f
		&& view->tanHalfFovY > 0.0f)
	{
		CameraLatchParams p = {};
		SetUp(&p, view->axis);
		p.maxTurn = MostTurn();
		p.scaleX = 1.0f / view->tanHalfFovX;
		p.scaleY = 1.0f / view->tanHalfFovY;
		float scaleX, scaleY;
		CameraLatch_WidenedScales(&p, &scaleX, &scaleY);
		wide.tanHalfFovX = 1.0f / scaleX;
		wide.tanHalfFovY = 1.0f / scaleY;
	}
	FX_SetupCamera(refdef, &wide, zfar, thermal, camera);
}

static bool MovesWithWeapon(const FxElemDef *elemDef, const FxDrawState *draw)
{
	if (!(elemDef->flags & 0x80) || draw->effect->bolt == 0xFF)
		return false;  // left behind in the world, as the smoke is
	const unsigned int handle = draw->system->bolts[draw->effect->bolt].dobjHandle;
	return handle == 0x800 || handle == 0x801;
}

// Ends the run of sprites being gathered, as FXIR_DrawSpriteElems does before a trail.
static void EndRun(FxDrawState *draw)
{
	auto *sprite = &draw->system->sprite;
	if (sprite->indexCount)
		FX_AddCodeSurf(draw->codeSurfGlob, sprite->material, sprite->indices, sprite->indexCount, sprite->name);
	memset(sprite, 0, sizeof(*sprite));
}

// For FXIR_DrawSpriteElems' call to FXIR_DrawElement (Store 1401250A9; a call hook). The renderer draws the sprites of one
// material that follow each other in the mesh together. One that moves with the player's weapon gets a run of its own, with
// its mark before it and a gap after it, so that it is drawn by itself and the renderer knows it.
extern "C" void Enhanced_DrawSpriteElement(const FxCamera *camera, const FxElemDef *elemDef, const void *elem,
	unsigned short elemHandle, FxDrawState *draw)
{
	unsigned short *gap;
	if (!r_lateLatch || r_lateLatch->current.integer == CAMERA_LATCH_OFF || !MovesWithWeapon(elemDef, draw))
	{
		FXIR_DrawElement(camera, elemDef, elem, elemHandle, draw);
		return;
	}
	EndRun(draw);
	if (R_ReserveCodeSurfIndices(draw->codeSurfGlob, 4, &gap))
		memcpy(gap, CAMERA_LATCH_WEAPON_MARK, sizeof(CAMERA_LATCH_WEAPON_MARK));
	FXIR_DrawElement(camera, elemDef, elem, elemHandle, draw);
	EndRun(draw);
	if (R_ReserveCodeSurfIndices(draw->codeSurfGlob, 4, &gap))
		memset(gap, 0, sizeof(CAMERA_LATCH_WEAPON_MARK));
}
