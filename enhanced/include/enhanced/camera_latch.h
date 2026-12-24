// enhanced/camera_latch.h: the late latch (P0043; docs/vulkan.md, "The late latch"): the frame's camera turned by what the
// mouse did after the frame read it. The arithmetic, and what the client (enhanced/client_mp/cl_latch.cpp), the raw input
// thread (enhanced/win32/win_rawinput.cpp) and the renderer (enhanced/gfx_vk/engine/vk_latch.cpp) tell each other. From
// black-ops-2-decomp's P0165.
//
// The camera turns about the eye, so a point's new clip position is its old one times one matrix, whichever world, view
// projection or world view projection matrix the old one came from. Vectors are rows, as in the engine: clip' = clip * T.
//
// The same arithmetic is in enhanced/gfx_vk/shaders/latch_camera.comp, which the GPU runs. Sines and cosines are series,
// exact to a float's last bits over the turns allowed, because Vulkan lets a GPU's own be wrong by half a thousandth.
#pragma once

enum CameraLatchMode  // r_lateLatch
{
	CAMERA_LATCH_OFF = 0,
	CAMERA_LATCH_CPU = 1,  // turned by the render thread as it submits the frame
	CAMERA_LATCH_GPU = 2,  // turned by the GPU as it reaches the frame's scene
};

struct CameraLatchParams  // std430: latch_camera.comp's Params
{
	int baseX, baseY;            // the mouse's running totals that are in the frame's view already
	float yawPerCount;           // radians to the left that a count to the right turns (negative)
	float pitchPerCount;         // radians down that a count towards the player turns
	float up[3];                 // the world's up in view space (right, up, forward)
	float maxTurn;               // the most either angle turns, in radians: what the culling allowed for
	float minPitch, maxPitch;    // how far the view may still turn up (negative) and down before the game's limit
	float scaleX, scaleY;        // the projection's [0][0] and [1][1]
	int fallbackX, fallbackY;    // the totals when the frame was submitted, for a GPU that reads a torn record
	float depthScale;            // the projection's [2][2]
	float addYaw, addPitch;      // radians turned besides: how far past its limit the mouse has the pitch, r_lateLatchTest's
	unsigned unused[3];
};
static_assert(sizeof(CameraLatchParams) == 80, "latch_camera.comp Params");

// What each matrix that depends on the camera is turned with: either each of its rows by itself, row'[j] = sum over k of
// row[k] * m[k][j], or, where the camera's side is down its columns, the rows mixed: rows'[j] = sum over k of rows[k] * m[k][j].
enum CameraLatchMatrix
{
	CAMERA_LATCH_CLIP,          // T: a matrix that ends in clip space (each row), or its transpose (mixed)
	CAMERA_LATCH_INVERSE_CLIP,  // T's inverse, transposed: the inverse of one (mixed), or that transposed (each row)
	CAMERA_LATCH_VIEW,          // the rotation from the old view space to the new: the same four forms of a matrix that
	                            // ends in view space (a rotation's inverse is its transpose)
	CAMERA_LATCH_MATRICES,
};
struct CameraLatchMatrices  // std430: latch_camera.comp's Turned
{
	unsigned turned;            // 0: the camera didn't turn, and every matrix stays as it is, to the bit
	unsigned unused[3];
	float m[CAMERA_LATCH_MATRICES][4][4];
};
static_assert(sizeof(CameraLatchMatrices) == 208, "latch_camera.comp Turned");

// The mouse's totals as the GPU reads them: one 16-byte store, checked, so half of one is never used.
struct CameraLatchLive
{
	int x, y;
	unsigned sequence, check;
};
static_assert(sizeof(CameraLatchLive) == 16, "latch_camera.comp Live");

constexpr float CAMERA_LATCH_MAX_TURN = 0.21f;  // 12 degrees

inline unsigned CameraLatch_Check(int x, int y, unsigned sequence)
{
	const unsigned uy = (unsigned)y;
	return (unsigned)x ^ (uy << 16 | uy >> 16) ^ sequence ^ 0x9E3779B9u;
}

inline float CameraLatch_Clamp(float v, float low, float high)
{
	return v < low ? low : v > high ? high : v;
}

inline void CameraLatch_SinCos(float a, float *s, float *c)
{
	const float q = a * a;
	*s = a * (1.0f - q * (1.0f / 6.0f - q * (1.0f / 120.0f - q * (1.0f / 5040.0f))));
	*c = 1.0f - q * (0.5f - q * (1.0f / 24.0f - q * (1.0f / 720.0f)));
}

// The two angles for the mouse's totals: yaw to the left, pitch down.
inline void CameraLatch_Turn(const CameraLatchParams *p, int x, int y, float *yaw, float *pitch)
{
	const int dx = (int)((unsigned)x - (unsigned)p->baseX);
	const int dy = (int)((unsigned)y - (unsigned)p->baseY);
	*yaw = CameraLatch_Clamp((float)dx * p->yawPerCount + p->addYaw, -p->maxTurn, p->maxTurn);
	*pitch = CameraLatch_Clamp(CameraLatch_Clamp((float)dy * p->pitchPerCount + p->addPitch, -p->maxTurn, p->maxTurn),
		p->minPitch, p->maxPitch);
}

// The turned camera's right, up and forward (columns j) in the frame's view space (rows i): pitch about its right, then
// yaw about the world's up. View space is left-handed, so the cross product's sign is the world's reversed.
inline void CameraLatch_Rotation(const float up[3], float yaw, float pitch, float r[3][3])
{
	float sy, cy, sp, cp;
	CameraLatch_SinCos(yaw, &sy, &cy);
	CameraLatch_SinCos(pitch, &sp, &cp);
	const float turned[3][3] = {{1.0f, 0.0f, 0.0f}, {0.0f, cp, sp}, {0.0f, -sp, cp}};
	for (int j = 0; j < 3; ++j)
	{
		const float *q = turned[j];
		const float along = (up[0] * q[0] + up[1] * q[1] + up[2] * q[2]) * (1.0f - cy);
		r[0][j] = q[0] * cy - (up[1] * q[2] - up[2] * q[1]) * sy + up[0] * along;
		r[1][j] = q[1] * cy - (up[2] * q[0] - up[0] * q[2]) * sy + up[1] * along;
		r[2][j] = q[2] * cy - (up[0] * q[1] - up[1] * q[0]) * sy + up[2] * along;
	}
}

// For the engine's projection (InfinitePerspectiveMatrix, Store 140308290): clip x and y are the view's scaled, w the
// depth, z the depth scaled and moved. With a view point v = (x, y, z), clip = (sx x, sy y, a z + b, z).
inline void CameraLatch_Matrices(const CameraLatchParams *p, int x, int y, CameraLatchMatrices *out)
{
	float yaw, pitch, r[3][3];
	CameraLatch_Turn(p, x, y, &yaw, &pitch);
	CameraLatch_Rotation(p->up, yaw, pitch, r);
	const float sx = p->scaleX, sy = p->scaleY, a = p->depthScale;
	const CameraLatchMatrices m = {yaw != 0.0f || pitch != 0.0f, {}, {
		{
			{r[0][0], r[0][1] * (sy / sx), r[0][2] * (a / sx), r[0][2] / sx},
			{r[1][0] * (sx / sy), r[1][1], r[1][2] * (a / sy), r[1][2] / sy},
			{0.0f, 0.0f, 1.0f, 0.0f},
			{r[2][0] * sx, r[2][1] * sy, a * (r[2][2] - 1.0f), r[2][2]},
		},
		{
			{r[0][0], r[0][1] * (sx / sy), 0.0f, r[0][2] * sx},
			{r[1][0] * (sy / sx), r[1][1], 0.0f, r[1][2] * sy},
			{r[2][0] * (a / sx), r[2][1] * (a / sy), 1.0f, a * (r[2][2] - 1.0f)},
			{r[2][0] / sx, r[2][1] / sy, 0.0f, r[2][2]},
		},
		{
			{r[0][0], r[0][1], r[0][2], 0.0f},
			{r[1][0], r[1][1], r[1][2], 0.0f},
			{r[2][0], r[2][1], r[2][2], 0.0f},
			{0.0f, 0.0f, 0.0f, 1.0f},
		},
	}};
	*out = m;
}

// The projection scales a culling frustum needs to hold every view the latch can turn to (at most maxTurn each way): the
// corners of the turned views, seen from the frame's.
inline void CameraLatch_WidenedScales(const CameraLatchParams *p, float *scaleX, float *scaleY)
{
	float tanX = 1.0f / p->scaleX, tanY = 1.0f / p->scaleY;
	for (int turn = 0; turn < 9; ++turn)
	{
		float r[3][3];
		CameraLatch_Rotation(p->up, (float)(turn % 3 - 1) * p->maxTurn, (float)(turn / 3 - 1) * p->maxTurn, r);
		for (int corner = 0; corner < 4; ++corner)
		{
			const float x = (corner & 1 ? 1.0f : -1.0f) / p->scaleX, y = (corner & 2 ? 1.0f : -1.0f) / p->scaleY;
			const float vx = x * r[0][0] + y * r[0][1] + r[0][2];
			const float vy = x * r[1][0] + y * r[1][1] + r[1][2];
			float vz = x * r[2][0] + y * r[2][1] + r[2][2];
			if (vz < 0.05f)
				vz = 0.05f;
			const float ax = (vx < 0.0f ? -vx : vx) / vz, ay = (vy < 0.0f ? -vy : vy) / vz;
			tanX = ax > tanX ? ax : tanX;
			tanY = ay > tanY ? ay : tanY;
		}
	}
	*scaleX = 1.0f / (tanX * 1.01f);
	*scaleY = 1.0f / (tanY * 1.01f);
}

// ---- the client's side (enhanced/client_mp/cl_latch.cpp) ----------------------------------------------------------------

struct GfxBackEndData;
struct GfxViewParms;

// Main thread, each IN_Frame: whether the mouse's movement goes to the game's view (no menu, console or other window has it).
void CameraLatch_MouseGoesToView(bool goes);
// Main thread, each CL_MouseMove that took the frame's counts. follows: they alone turn the view, by yawPerCount and
// pitchPerCount radians each; turn: the most either angle turned this frame, in radians.
void CameraLatch_MouseTurned(bool follows, float yawPerCount, float pitchPerCount, float turn);
// Main thread, a CL_MouseMove that left the counts for the next frame: this one's view has the last one's.
void CameraLatch_MouseHeld();
// Main thread: the predicted player's view angles (pitch, yaw) with every count the frame took in them. False when they
// aren't the player's to turn freely just now, or the renderer isn't Vulkan's.
bool CameraLatch_NewestAngles(float angles[2]);  // the pitch stopped at its limit
// Main thread, before a scene is culled: decides whether and how its camera is latched, keeps that for the render thread and
// gives the view to cull with: wide enough for the latest turn, or culledWith.
const GfxViewParms *CameraLatch_BeginScene(const GfxBackEndData *data, const GfxViewParms *viewParms, const GfxViewParms *culledWith);

// What is in front of the indices of a sprite of an effect on the player's own weapon, in the effects' mesh: a muzzle flash
// stays with the weapon, which moves with the camera. No draw reads it, and no sprite's vertex has the first number.
constexpr unsigned short CAMERA_LATCH_WEAPON_MARK[4] = {0xFFFF, 0x4C54, 0x4348, 0x5750};

// Render thread: how the scene in this frame's data is latched. CAMERA_LATCH_OFF: not at all.
CameraLatchMode CameraLatch_SceneParams(const GfxBackEndData *data, CameraLatchParams *params);

// The renderer's settings and whether it can latch (enhanced/gfx_vk/engine/vk_latch.cpp).
struct dvar_t;
extern const dvar_t *r_lateLatch;           // null: the renderer isn't Vulkan's
extern const dvar_t *r_lateLatchTest;       // 1: the latch turns the camera by the angles below, 2: the frame's own view does
extern const dvar_t *r_lateLatchTestYaw;    // degrees to the left
extern const dvar_t *r_lateLatchTestPitch;  // and down
bool VkLatch_Available();

// ---- the mouse (enhanced/win32/win_rawinput.cpp) ------------------------------------------------------------------------

// Any thread, without a lock: every count so far. They wrap.
void CameraLatch_MouseNow(int *x, int *y);
// The renderer's record for the GPU to read, written at every mouse report from now on; null takes it back, and returns once
// no write is under way. Not on the drawing path.
void CameraLatch_SetLive(CameraLatchLive *record);
