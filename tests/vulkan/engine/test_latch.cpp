// sources: vk_latch.cpp vk_draw.cpp vk_state.cpp
// The late latch (vk_latch.cpp, enhanced/include/enhanced/camera_latch.h). A scene drawn with the camera turned late has to be
// the scene drawn with the camera really turned: with shaders that use the camera's matrices each way the game's do, with the
// CPU's turn and the GPU's, whatever the draws share. And the scene with nothing to turn has to be the one without the latch,
// to the bit.
#include <math.h>
#include <stdarg.h>
#include <string.h>

#include <random>
#include <string>
#include <vector>

#define WITH_LATCH
#include "check.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/rb_backend.h"
#include "qcommon/dvar.h"
#include "universal/q_shared.h"
#include "gfx_wide.h"
#include "vk_latch.h"
#include "vk_pipelines.h"
#include "../sm3_asm.cpp"

// ---- the exe's and the client's side -------------------------------------------------------------------------------
GfxRenderTarget gfxRenderTargets[17];
GfxCmdBufState gfxCmdBufState;
DxGlobals dx;
unsigned int s_decodeSamplerFilterState[32];
unsigned int data_144432698 = 16, data_14443269C = 4;
bool g_slopeScaleDepthBias = true;
static dvar_t s_zero;
const dvar_t *r_polygonOffsetScale = &s_zero, *r_polygonOffsetBias = &s_zero, *r_polygonOffsetBiasMult = &s_zero;
void R_Set3D(GfxCmdBufSourceState *) {}
void R_GetViewport(const GfxCmdBufSourceState *, GfxViewport *) {}
void R_SetViewport(GfxCmdBufState *, const GfxViewport *) {}
void R_UpdateViewport(GfxCmdBufSourceState *, const GfxViewport *) {}

// vk_pipelines.cpp's side, which test_pipelines.cpp tests
void VkPipelines_ShaderMade(const GfxVkShader *) {}
void VkPipelines_DrawWaited(const GfxCmdBufState *, double) {}
void VkPipelines_Stop() {}
const dvar_t *Dvar_RegisterInt(const char *, int, int, int, unsigned int, const char *) { return &s_zero; }
const dvar_t *Dvar_RegisterFloat(const char *, float, float, float, unsigned int, const char *) { return &s_zero; }

void Com_Error(errorParm_t, const char *format, ...)
{
	char text[512];
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	CHECK(false, "the game ended: %s", text);
}

static CameraLatchMode s_mode;
static CameraLatchParams s_params;
static CameraLatchLive *s_live;
static int s_mouse[2], s_mouseReads;

CameraLatchMode CameraLatch_SceneParams(const GfxBackEndData *, CameraLatchParams *params)
{
	*params = s_params;
	return s_mode;
}

void CameraLatch_MouseNow(int *x, int *y)
{
	s_mouseReads++;
	*x = s_mouse[0];
	*y = s_mouse[1];
}

void CameraLatch_SetLive(CameraLatchLive *record) { s_live = record; }

static void Report(int x, int y, bool torn = false)  // what the raw input thread leaves for the GPU
{
	static unsigned s_sequence;
	const unsigned sequence = ++s_sequence;
	*s_live = {x, y, sequence, CameraLatch_Check(x, y, sequence) ^ (torn ? 1 : 0)};
}

// ---- the frame -------------------------------------------------------------------------------------------------------
enum { SIZE = 256 };
static GfxDevice s_device;
static VkCommandBuffer s_cmd;
static VkTexture s_color, s_depth;
static GfxVkBuffer s_readback, s_wideReadback;  // with HDR, the target's second image too (gfx_wide.h)
typedef std::vector<u32> Picture;
static u32 s_meshUsed;

GfxDevice *VkRecording()
{
	if (!s_cmd)
	{
		s_cmd = GfxVk_BeginFrame();
		s_device.Begin(s_cmd);
		GfxVkImage *targets[1] = {&s_color.image};
		s_device.SetRenderTargets(1, targets, &s_depth.image);
		const int full[4] = {0, 0, SIZE, SIZE};
		s_device.SetViewport(full, 0, 1);
		s_device.SetScissor(full);
		const float black[4] = {};
		s_device.ClearColor(&s_color.image, black);
		if (s_color.image.wide)
			s_device.ClearColor(&s_color.image.wide->color, black);
		s_device.ClearDepthStencil(&s_depth.image, true, 1, true, 0);
	}
	return &s_device;
}

VkCommandBuffer VkCommands()
{
	VkRecording()->EndPass();
	return s_cmd;
}

void VkTexture_Release(VkTexture *) {}

static void Flush()  // VkFrame_Flush
{
	s_device.EndPass();
	VkLatch_Submitting(false);
	s_cmd = GfxVk_Flush();
	VkLatch_Flushed(s_cmd);
	s_device.Continue(s_cmd);
}

static void EndFrame()  // VkFrame_Submit
{
	VkRecording()->CopyImageToBuffer(&s_color.image, &s_readback);
	if (s_color.image.wide)
		s_device.CopyImageToBuffer(&s_color.image.wide->color, &s_wideReadback);
	s_device.End();
	s_cmd = VK_NULL_HANDLE;
	VkLatch_Submitting(true);
	CHECK(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);
}

static Picture Pixels()
{
	vk.DeviceWaitIdle(gfxVk.device);
	s_meshUsed = 0;
	const u32 *pixels = (const u32 *)s_readback.allocation.mapped;
	Picture picture(pixels, pixels + SIZE * SIZE);
	const _Float16 *wide = (const _Float16 *)s_wideReadback.allocation.mapped;
	for (u32 i = 0; s_color.image.wide && i < SIZE * SIZE; i++)
	{
		u32 pixel = 0;
		for (u32 c = 0; c < 4; c++)
			pixel |= (u32)(fminf(fmaxf((float)wide[i * 4 + c], 0), 1) * 255 + 0.5f) << c * 8;
		picture.push_back(pixel);
	}
	return picture;
}

static VkTexture MakeTarget(u32 d3dFormat, u32 usage)
{
	VkTexture texture = {};
	texture.d3dFormat = d3dFormat;
	texture.references = 1;
	CHECK(GfxVkD3d9_Format(d3dFormat, &texture.format), "format %x", d3dFormat);
	GfxVkImageParms parms = {};
	parms.format = texture.format.format;
	parms.width = parms.height = SIZE;
	parms.depth = parms.mipLevels = parms.arrayLayers = 1;
	parms.samples = VK_SAMPLE_COUNT_1_BIT;
	parms.components = texture.format.components;
	parms.usage = usage | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
	CHECK(GfxVkImage_Create(&texture.image, &parms), "image: %s", gfxVk.error);
	return texture;
}

// ---- the camera, worked out in doubles from the angles -----------------------------------------------------------------
static const double RAD = 3.14159265358979323846 / 180.0;
static const double DEPTH_SCALE = 0.9995117, Z_NEAR = 4;

struct Matrix
{
	double m[4][4];
};

static Matrix Multiply(const Matrix &a, const Matrix &b)
{
	Matrix r = {};
	for (int i = 0; i < 4; i++)
		for (int j = 0; j < 4; j++)
			for (int k = 0; k < 4; k++)
				r.m[i][j] += a.m[i][k] * b.m[k][j];
	return r;
}

static Matrix Inverse(const Matrix &a)
{
	double w[4][8] = {};
	for (int i = 0; i < 4; i++)
		for (int j = 0; j < 4; j++)
			w[i][j] = a.m[i][j], w[i][4 + j] = i == j;
	for (int c = 0; c < 4; c++)
	{
		int pivot = c;
		for (int i = c; i < 4; i++)
			if (fabs(w[i][c]) > fabs(w[pivot][c]))
				pivot = i;
		for (int j = 0; j < 8; j++)
			std::swap(w[c][j], w[pivot][j]);
		const double scale = 1 / w[c][c];
		for (double &v : w[c])
			v *= scale;
		for (int i = 0; i < 4; i++)
			for (int j = 7; i != c && j >= 0; j--)
				w[i][j] -= w[i][c] * w[c][j];
	}
	Matrix r;
	for (int i = 0; i < 4; i++)
		for (int j = 0; j < 4; j++)
			r.m[i][j] = w[i][4 + j];
	return r;
}

struct View
{
	double axis[3][3];  // forward, left, up
	double sx, sy;
	Matrix view, projection;
};

static View MakeView(double pitch, double yaw, double sx, double sy, double zNear = Z_NEAR)
{
	const double sp = sin(pitch), cp = cos(pitch), sny = sin(yaw), cy = cos(yaw);
	View v = {{{cp * cy, cp * sny, -sp}, {-sny, cy, 0}, {sp * cy, sp * sny, cp}}, sx, sy, {}, {}};
	for (int i = 0; i < 3; i++)
	{
		v.view.m[i][0] = -v.axis[1][i];
		v.view.m[i][1] = v.axis[2][i];
		v.view.m[i][2] = v.axis[0][i];
	}
	v.view.m[3][3] = 1;
	v.projection.m[0][0] = sx;
	v.projection.m[1][1] = sy;
	v.projection.m[2][2] = DEPTH_SCALE;
	v.projection.m[2][3] = 1;
	v.projection.m[3][2] = -zNear * DEPTH_SCALE;
	return v;
}

static CameraLatchParams Params(const View &v, double pitch)
{
	CameraLatchParams p = {};
	p.up[0] = (float)-v.axis[1][2];
	p.up[1] = (float)v.axis[2][2];
	p.up[2] = (float)v.axis[0][2];
	p.maxTurn = CAMERA_LATCH_MAX_TURN;
	p.minPitch = (float)(-85 * RAD - pitch);
	p.maxPitch = (float)(85 * RAD - pitch);
	p.scaleX = (float)v.sx;
	p.scaleY = (float)v.sy;
	p.depthScale = (float)DEPTH_SCALE;
	return p;
}

// ---- the arithmetic ----------------------------------------------------------------------------------------------------
static void TestArithmetic()
{
	std::mt19937 rng(43);
	std::uniform_real_distribution<double> unit(-1, 1);
	double worst = 0;
	for (int i = 0; i < 20000; i++)
	{
		const double pitch = unit(rng) * 84 * RAD, yaw = unit(rng) * 180 * RAD;
		const double sx = 1 / tan((20 + 40 * fabs(unit(rng))) * RAD), sy = sx * (1.2 + 0.8 * fabs(unit(rng)));
		const View view = MakeView(pitch, yaw, sx, sy);
		CameraLatchParams p = Params(view, pitch);
		p.baseX = (int)rng();
		p.baseY = (int)rng();
		p.yawPerCount = (float)(-0.0066 * 1.5 * RAD);
		p.pitchPerCount = -p.yawPerCount * (i % 2 ? 1 : -1);
		// across the totals' wrap too
		const int dx = (int)(unit(rng) * 900), dy = (int)(unit(rng) * 900);
		CameraLatchMatrices m;
		CameraLatch_Matrices(&p, (int)((unsigned)p.baseX + (unsigned)dx), (int)((unsigned)p.baseY + (unsigned)dy), &m);
		const double turnedPitch = fmin(fmax(pitch + dy * (double)p.pitchPerCount, -85 * RAD), 85 * RAD);
		const View turned = MakeView(turnedPitch, yaw + dx * (double)p.yawPerCount, sx, sy);
		const Matrix vp = Multiply(view.view, view.projection), want = Multiply(turned.view, turned.projection);
		const Matrix inverse = Inverse(vp), wantInverse = Inverse(want);
		for (int row = 0; row < 4; row++)
			for (int j = 0; j < 4; j++)
			{
				double clip = 0, back = 0, eye = 0;
				for (int k = 0; k < 4; k++)
				{
					clip += vp.m[row][k] * m.m[CAMERA_LATCH_CLIP][k][j];
					back += inverse.m[k][row] * m.m[CAMERA_LATCH_INVERSE_CLIP][k][j];
					eye += view.view.m[row][k] * m.m[CAMERA_LATCH_VIEW][k][j];
				}
				const double scale = 1 + fabs(want.m[row][j]);
				worst = fmax(worst, fabs(clip - want.m[row][j]) / scale);
				worst = fmax(worst, fabs(back - wantInverse.m[j][row]) / (1 + fabs(wantInverse.m[j][row])));
				worst = fmax(worst, fabs(eye - turned.view.m[row][j]));
			}
		// every corner of the turned view is in the view culled with
		p.maxTurn = (float)((0.5 + 11.5 * fabs(unit(rng))) * RAD);
		float wx, wy;
		CameraLatch_WidenedScales(&p, &wx, &wy);
		CHECK(wx <= p.scaleX && wy <= p.scaleY && wx > 0 && wy > 0, "never narrower");
		const View far = MakeView(pitch + unit(rng) * p.maxTurn, yaw + unit(rng) * p.maxTurn, sx, sy);
		for (int corner = 0; corner < 4; corner++)
		{
			double point[3], eye[3] = {};
			for (int k = 0; k < 3; k++)
				point[k] = far.axis[0][k] - far.axis[1][k] * (corner & 1 ? 1 : -1) / sx + far.axis[2][k] * (corner & 2 ? 1 : -1) / sy;
			for (int k = 0; k < 3; k++)
				for (int c = 0; c < 3; c++)
					eye[c] += point[k] * view.view.m[k][c];
			CHECK(eye[2] > 0 && fabs(eye[0] * wx) <= eye[2] && fabs(eye[1] * wy) <= eye[2], "a turned corner outside the culled view");
		}
	}
	CHECK(worst < 2e-6, "the turn is off by %g", worst);
	CameraLatchParams p = Params(MakeView(0.3, 1.1, 1.2, 2.1), 0.3);
	p.yawPerCount = p.pitchPerCount = 0.001f;
	CameraLatchMatrices m;
	CameraLatch_Matrices(&p, 0, 0, &m);
	CHECK(!m.turned, "turned without a movement");
	CameraLatch_Matrices(&p, 0, -1, &m);
	CHECK(m.turned, "a count doesn't turn");
	printf("arithmetic: 20000 views, worst %g\n", worst);
}

// ---- the scene -------------------------------------------------------------------------------------------------------
enum : u32 { PLAIN = 0x18004800, LESS_EQUAL = 1 | 3 << 2, EQUAL = 2 << 2 };

struct Vertex
{
	float position[4];
	float color[4];
};

static MaterialVertexShader VertexShader(const char *body)
{
	std::string error;
	const std::vector<u32> tokens = Sm3_Assemble(std::string("vs_3_0\ndef c60, 0.5, -0.5, 1, 0.001\ndcl_position v0\ndcl_texcoord0 v1\n"
		"dcl_position o0\ndcl_texcoord0 o1\n") + body, &error);
	CHECK(!tokens.empty(), "%s: %s", body, error.c_str());
	MaterialVertexShader shader = {};
	shader.name = "a vertex shader";
	shader.vs = (IDirect3DVertexShader9 *)VkShader_Create(GFXVK_VS, tokens.data(), (u32)tokens.size(), shader.name);
	return shader;
}

static struct
{
	// c0-c3 the view projection transposed, c4-c7 the world: nearly every pass of the game's
	MaterialVertexShader usual, depthOnly;
	MaterialVertexShader screen;        // the same, with the place on the screen passed on, as for the resolved scene or its depth
	MaterialVertexShader whole;         // c0-c3 the world view projection transposed
	MaterialVertexShader twoSteps;      // c0-c3 the world view transposed, c4-c7 the projection transposed: particle clouds
	MaterialVertexShader rows;          // c0-c3 the view projection as it is, c4-c7 the world
	MaterialVertexShader eye;           // usual, and c12-c14 the world view's inverse: the view's axes in object space
	MaterialVertexShader eyeTransposed; // usual, and c28-c29 the same transposed
	MaterialVertexShader back;          // c0-c3, and c8-c11 the inverse view projection transposed: from the screen to the world
	MaterialVertexShader part;          // usual, and only two rows of the view projection at c20
	MaterialPixelShader color;
	const GfxVkVertexLayout *layout;
} s_shaders;

static void MakeShaders()
{
	const std::string world = "dp4 r0.x, v0, c4\ndp4 r0.y, v0, c5\ndp4 r0.z, v0, c6\nmov r0.w, c60.z\n";
	const std::string clip = "dp4 r1.x, r0, c0\ndp4 r1.y, r0, c1\ndp4 r1.z, r0, c2\ndp4 r1.w, r0, c3\nmov o0, r1\n";
	s_shaders.usual = VertexShader((world + clip + "mov o1, v1\n").c_str());
	s_shaders.depthOnly = VertexShader((world + clip + "mov o1, c60\n").c_str());
	s_shaders.screen = VertexShader((world + clip + "rcp r2.x, r1.w\nmul r2, r1, r2.x\nmad o1, r2, c60.x, c60.x\n").c_str());
	s_shaders.whole = VertexShader("dp4 o0.x, v0, c0\ndp4 o0.y, v0, c1\ndp4 o0.z, v0, c2\ndp4 o0.w, v0, c3\nmov o1, v1\n");
	s_shaders.twoSteps = VertexShader("dp4 r0.x, v0, c0\ndp4 r0.y, v0, c1\ndp4 r0.z, v0, c2\nmov r0.w, c60.z\n"
		"dp4 o0.x, r0, c4\ndp4 o0.y, r0, c5\ndp4 o0.z, r0, c6\ndp4 o0.w, r0, c7\nmov o1, v1\n");
	s_shaders.rows = VertexShader((world + "mul r1, r0.x, c0\nmad r1, r0.y, c1, r1\nmad r1, r0.z, c2, r1\nadd o0, r1, c3\nmov o1, v1\n").c_str());
	s_shaders.eye = VertexShader((world + clip + "mov r2, c14\nmad o1, r2, c60.x, c60.x\n").c_str());
	s_shaders.eyeTransposed = VertexShader((world + clip + "mov r2, c60.x\nmov r2.x, c28.z\nmov r2.y, c29.z\nmad o1, r2, c60.x, c60.x\n").c_str());
	s_shaders.back = VertexShader((world + clip + "dp4 r2.x, r1, c8\ndp4 r2.y, r1, c9\ndp4 r2.z, r1, c10\ndp4 r2.w, r1, c11\n"
		"rcp r3.x, r2.w\nmul r2, r2, r3.x\nmad o1, r2, c60.w, c60.x\n").c_str());
	s_shaders.part = VertexShader((world + clip + "mov r2, c60.x\ndp4 r2.x, r0, c20\ndp4 r2.y, r0, c21\nmad o1, r2, c60.w, c60.x\n").c_str());
	CHECK(VkShaderOf(s_shaders.part.vs)->floatConstants == 22, "reads %u registers", VkShaderOf(s_shaders.part.vs)->floatConstants);
	std::string error;
	const std::vector<u32> tokens = Sm3_Assemble("ps_3_0\ndcl_texcoord0 v0\nmov oC0, v0\n", &error);
	s_shaders.color.name = "a pixel shader";
	s_shaders.color.ps = (IDirect3DPixelShader9 *)VkShader_Create(GFXVK_PS, tokens.data(), (u32)tokens.size(), s_shaders.color.name);
	const D3DVERTEXELEMENT9 elements[] = {{0, 0, 3, 0, 0, 0}, {0, 16, 3, 0, 5, 0}, {0xFF, 0, 17, 0, 0, 0}};
	s_shaders.layout = VkLayout_Create(elements);
	gfxCmdBufState.prim.vertexDecl = (IDirect3DVertexDeclaration9 *)s_shaders.layout;
}

static VkGeometryBuffer s_mesh, s_indices;  // for indexed draws: a frame's vertices, and 0, 1, 2...

extern "C" void Vk_R_ChangeState_0(GfxCmdBufState *state, unsigned int stateBits0);
extern "C" void Vk_R_ChangeState_1(GfxCmdBufState *state, unsigned int stateBits1);

static void States(u32 bits1)
{
	Vk_R_ChangeState_0(&gfxCmdBufState, PLAIN);
	gfxCmdBufState.refStateBits[0] = PLAIN;
	Vk_R_ChangeState_1(&gfxCmdBufState, bits1);
	gfxCmdBufState.refStateBits[1] = bits1;
}

enum { VIEW = 0x54, PROJECTION = 0x58, VIEW_PROJECTION = 0x5C, WORLD = 0x68, WORLD_VIEW = 0x6C, WORLD_VIEW_PROJECTION = 0x70 };

// The engine's side of a draw: the matrices its source state stands for, and R_SetVertexShaderConstantFromCode's part.
struct Scene
{
	View view;
	GfxCmdBufSourceState source = {};
	GfxViewParms viewParms = {}, otherParms = {};
	Matrix world = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};
	bool flushes = false;

	explicit Scene(const View &v) : view(v)
	{
		source.viewMode = 1;
		source.viewParms3D = &viewParms;
	}

	void Set(u32 dest, u32 code, u32 rowCount)
	{
		const View near = MakeView(0, 0, view.sx, view.sy, 1);  // the weapon's projection
		const Matrix &projection = source.depthHackFlags == 2 ? near.projection : view.projection;
		Matrix m;
		switch (code & ~3u)
		{
		case VIEW: m = view.view; break;
		case PROJECTION: m = projection; break;
		case VIEW_PROJECTION: m = Multiply(view.view, projection); break;
		case WORLD: m = world; break;
		case WORLD_VIEW: m = Multiply(world, view.view); break;
		default: m = Multiply(world, Multiply(view.view, projection)); break;
		}
		if (code & 1)
			m = Inverse(m);
		float rows[4][4];
		const bool transposed = (code & 3) == 2 || (code & 3) == 3;
		for (int i = 0; i < 4; i++)
			for (int j = 0; j < 4; j++)
				rows[i][j] = (float)(transposed ? m.m[j][i] : m.m[i][j]);
		VkConstants_SetMatrix(dest, rows[0], rowCount, VkLatch_MatrixKind(&source, code, 0, rowCount));
	}

	void Usual()
	{
		Set(0, VIEW_PROJECTION + 2, 4);
		Set(4, WORLD + 2, 4);
	}

	void Draw(const MaterialVertexShader &vs, const std::vector<Vertex> &vertices, bool pixels = true)
	{
		gfxCmdBufState.vertexShader = &vs;
		gfxCmdBufState.pixelShader = pixels ? &s_shaders.color : nullptr;
		VkDraw_Up(&gfxCmdBufState.prim, 4, (u32)vertices.size() / 3, vertices.data(), sizeof(Vertex));
	}

	void DrawIndexed(const MaterialVertexShader &vs, const std::vector<Vertex> &vertices)
	{
		gfxCmdBufState.vertexShader = &vs;
		gfxCmdBufState.pixelShader = &s_shaders.color;
		memcpy((char *)s_mesh.buffer.allocation.mapped + s_meshUsed, vertices.data(), vertices.size() * sizeof(Vertex));
		GfxCmdBufPrimState *prim = &gfxCmdBufState.prim;
		prim->streams[0].vb = (IDirect3DVertexBuffer9 *)&s_mesh;
		prim->streams[0].offset = s_meshUsed;
		prim->streams[0].stride = sizeof(Vertex);
		prim->indexBuffer = (IDirect3DIndexBuffer9 *)&s_indices;
		s_meshUsed += (u32)(vertices.size() * sizeof(Vertex));
		VkDraw_Indexed(prim, 0, (u32)vertices.size() / 3);
	}

	// Copies of a map model (P0058). At once with the latch, one by one in the pictures it is compared with.
	void DrawModels(const MaterialVertexShader &vs, const std::vector<Vertex> &vertices, const std::vector<Matrix> &places, u32 dest)
	{
		static dvar_t setting;
		setting.current.enabled = s_mode != CAMERA_LATCH_OFF;
		r_vkModelInstancing = &setting;
		CHECK(VkShaderOf(vs.vs)->instanced, "no variant");
		DrawIndexed(vs, std::vector<Vertex>(vertices.begin(), vertices.begin() + 3));  // sets the streams
		GfxCmdBufPrimState *prim = &gfxCmdBufState.prim;
		prim->streams[0].offset = s_meshUsed;
		memcpy((char *)s_mesh.buffer.allocation.mapped + s_meshUsed, vertices.data(), vertices.size() * sizeof(Vertex));
		s_meshUsed += (u32)(vertices.size() * sizeof(Vertex));
		const u64 before = vkDrawStats.models;
		VkDraw_ModelsBegin(prim, 0, (u32)vertices.size() / 3, (u32)places.size());
		for (const Matrix &place : places)
		{
			world = place;
			Usual();
			if (dest)
				Set(dest, VIEW_PROJECTION + 2, 4);
			VkDraw_Model();
		}
		VkDraw_ModelsEnd();
		CHECK(vkDrawStats.models - before == (setting.current.enabled ? places.size() : 0), "%u models at once",
			(u32)(vkDrawStats.models - before));
	}
};

static void MakeMesh()
{
	const u32 usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
	CHECK(GfxVkBuffer_Create(&s_mesh.buffer, 1 << 16, usage, true) && GfxVkBuffer_Create(&s_indices.buffer, 1024, usage, true), "buffers");
	s_mesh.current = s_mesh.buffer.buffer;
	s_indices.current = s_indices.buffer.buffer;
	for (u32 i = 0; i < 512; i++)
		((u16 *)s_indices.buffer.allocation.mapped)[i] = (u16)i;
}

// Tetrahedra all around the eye, each in its own object space, coloured by corner.
static std::vector<Vertex> Shape(std::mt19937 &rng, float size)
{
	std::uniform_real_distribution<float> unit(-1, 1);
	float corner[4][3], color[4][4];
	for (int i = 0; i < 4; i++)
		for (int k = 0; k < 4; k++)
		{
			if (k < 3)
				corner[i][k] = unit(rng) * size;
			color[i][k] = 0.5f + 0.5f * unit(rng);
		}
	std::vector<Vertex> out;
	for (int face = 0; face < 4; face++)
		for (int i = 0; i < 3; i++)
		{
			const int c = (face + i) % 4;
			out.push_back({{corner[c][0], corner[c][1], corner[c][2], 1}, {color[c][0], color[c][1], color[c][2], color[c][3]}});
		}
	return out;
}

static Matrix Place(std::mt19937 &rng, double distance)
{
	std::uniform_real_distribution<double> unit(-1, 1);
	Matrix m = MakeView(unit(rng) * 3, unit(rng) * 3, 1, 1).view;
	double direction[3], length = 0;
	do
	{
		length = 0;
		for (double &d : direction)
			d = unit(rng), length += d * d;
	} while (length > 1 || length < 0.01);
	for (int k = 0; k < 3; k++)
		m.m[3][k] = direction[k] / sqrt(length) * distance * (1 + 0.5 * unit(rng));
	return m;
}

// The whole scene. `gun`: the camera the weapon and what is flat are drawn with; the scene's own but for the reference, which
// has to have them where the late picture has them: where the frame put them.
static void DrawScene(Scene &scene, const View &gun, u32 seed)
{
	std::mt19937 rng(seed);
	// Before the camera's scene: a shadow map's camera, which isn't its (drawn into the same target here). Then the same
	// registers go to the scene.
	States(LESS_EQUAL);
	Scene shadow(MakeView(0.7, 0.3, 2, 2));
	shadow.source.viewParms3D = &scene.otherParms;
	shadow.world = Place(rng, 60);
	shadow.Usual();
	shadow.Draw(s_shaders.usual, Shape(rng, 10));

	// and something drawn with the very matrices the scene goes on with, before it is one
	Scene before(gun);
	const Matrix first = Place(rng, 100);
	const std::vector<Vertex> firstShape = Shape(rng, 40);
	before.world = scene.world = first;
	before.Usual();
	before.Draw(s_shaders.usual, firstShape);

	VkLatch_BeginScene(nullptr, &scene.viewParms);
	scene.Usual();
	scene.Draw(s_shaders.usual, firstShape);
	// a depth prepass and the surfaces it was for, through other shaders and with other constants between
	std::vector<Matrix> places;
	std::vector<std::vector<Vertex>> shapes;
	for (int i = 0; i < 60; i++)
	{
		places.push_back(Place(rng, 100));
		shapes.push_back(Shape(rng, 40));
	}
	for (int i = 0; i < 60; i++)
	{
		scene.world = places[i];
		scene.Usual();
		scene.Draw(s_shaders.depthOnly, shapes[i], false);
	}
	if (scene.flushes)
		Flush();
	States(EQUAL);
	for (int i = 0; i < 60; i++)
	{
		scene.world = places[i];
		scene.Usual();
		switch (i % 5)
		{
		case 0:
			scene.Draw(s_shaders.usual, shapes[i]);
			break;
		case 1:
			scene.Draw(s_shaders.screen, shapes[i]);
			break;
		case 2:
			scene.Set(12, WORLD_VIEW + 1, 3);
			scene.Draw(s_shaders.eye, shapes[i]);
			break;
		case 3:
			scene.Set(20, VIEW_PROJECTION + 2, 4);
			scene.Draw(s_shaders.part, shapes[i]);
			break;
		default:
			scene.Set(8, VIEW_PROJECTION + 3, 4);
			scene.Draw(s_shaders.back, shapes[i]);
			break;
		}
	}
	if (scene.flushes)
		Flush();
	States(LESS_EQUAL);
	for (int i = 0; i < 60; i++)
	{
		scene.world = Place(rng, 100);
		const std::vector<Vertex> shape = Shape(rng, 20);
		switch (i % 7)
		{
		case 0:
			scene.Set(0, WORLD_VIEW_PROJECTION + 2, 4);
			scene.Draw(s_shaders.whole, shape);
			break;
		case 1:
			scene.Set(0, WORLD_VIEW + 2, 4);
			scene.Set(4, PROJECTION + 2, 4);
			scene.Draw(s_shaders.twoSteps, shape);
			break;
		case 2:
			scene.Set(0, VIEW_PROJECTION, 4);
			scene.Set(4, WORLD + 2, 4);
			scene.Draw(s_shaders.rows, shape);
			break;
		case 3:
			scene.Usual();
			scene.Set(28, WORLD_VIEW + 3, 2);
			scene.Draw(s_shaders.eyeTransposed, shape);
			break;
		case 4:
		{
			// the weapon, through the registers the scene's matrix is in
			Scene weapon(gun);
			weapon.source.viewParms3D = &scene.viewParms;
			weapon.source.depthHackFlags = 2;
			const Matrix hand = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {i * 0.5 - 15, -8, 30, 1}}};
			weapon.world = Multiply(hand, Inverse(gun.view));
			weapon.Usual();
			std::vector<Vertex> small = shape;
			for (Vertex &v : small)
				for (int k = 0; k < 3; k++)
					v.position[k] *= 0.15f;
			weapon.Draw(s_shaders.usual, small);
			scene.Usual();                       // and back, with values the registers had before it
			scene.Draw(s_shaders.usual, shape);
			scene.Draw(s_shaders.screen, shape);  // another shader, nothing set in between
			break;
		}
		case 5:
		{
			// a sprite of the weapon's muzzle flash: the scene's matrices, and it stays where the frame's camera puts it
			Scene flash(gun);
			flash.source.viewParms3D = &scene.viewParms;
			flash.world = scene.world;
			scene.Usual();
			scene.Draw(s_shaders.screen, shape);
			flash.Usual();
			vkLatch.still = vkLatch.viewParms != nullptr;
			flash.DrawIndexed(s_shaders.screen, shape);
			CHECK(!vkLatch.still, "the next draw is the weapon's too");
			// what it left in the registers turns again
			scene.Usual();
			scene.Draw(s_shaders.usual, shape);
			break;
		}
		default:
		{
			// what the CPU places in clip space with the camera (RB_SetIdentity): the sun, the lights' queries
			std::vector<Vertex> placed = shape;
			const Matrix m = Multiply(scene.world, Multiply(scene.view.view, scene.view.projection));
			for (Vertex &v : placed)
			{
				float p[4] = {};
				for (int c = 0; c < 4; c++)
					for (int k = 0; k < 4; k++)
						p[c] += (float)(v.position[k] * m.m[k][c]);
				memcpy(v.position, p, sizeof(p));
			}
			static const float identity[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
			scene.source.viewMode = 3;
			vkLatch.billboards = true;
			VkConstants_SetMatrix(0, identity[0], 4, VkLatch_MatrixKind(&scene.source, VIEW_PROJECTION + 2, 0, 4));
			vkLatch.billboards = false;
			scene.Draw(s_shaders.whole, placed);
			scene.source.viewMode = 1;
			break;
		}
		}
		if (scene.flushes && i % 20 == 10)
			Flush();
	}
	for (const MaterialVertexShader *vs : {&s_shaders.usual, &s_shaders.part})
	{
		// the second takes only two rows of a matrix at its last registers, and the latch turns all four
		std::vector<Matrix> copies;
		for (int i = 0; i < 9; i++)
			copies.push_back(Place(rng, 100));
		scene.DrawModels(*vs, Shape(rng, 20), copies, vs == &s_shaders.part ? 20 : 0);
		scene.world = Place(rng, 100);
		scene.Usual();
		scene.Draw(s_shaders.usual, Shape(rng, 20));
	}
	// flat, over it all: through the same registers, with the same values the billboards' matrix had
	static const float identity[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
	scene.source.viewMode = 2;
	VkConstants_SetMatrix(0, identity[0], 4, VkLatch_MatrixKind(&scene.source, VIEW_PROJECTION + 2, 0, 4));
	const std::vector<Vertex> flat = {{{-0.9f, 0.9f, 0, 1}, {1, 1, 1, 1}}, {{-0.6f, 0.9f, 0, 1}, {1, 1, 1, 1}}, {{-0.9f, 0.6f, 0, 1}, {1, 1, 1, 1}}};
	scene.Draw(s_shaders.whole, flat);
	scene.source.viewMode = 1;
}

static Picture DrawLatched(const View &view, u32 seed, CameraLatchMode mode, bool flushes)
{
	s_mode = mode;
	Scene scene(view);
	scene.flushes = flushes;
	DrawScene(scene, view, seed);
	EndFrame();
	return Pixels();
}

// How many pixels differ by more than one step of a channel, and how many at all.
static void Compare(const Picture &a, const Picture &b, u32 *different, u32 *off)
{
	*different = *off = 0;
	for (size_t i = 0; i < a.size(); i++)
	{
		int most = 0;
		for (int c = 0; c < 32; c += 8)
			most = std::max(most, abs((int)(a[i] >> c & 0xFF) - (int)(b[i] >> c & 0xFF)));
		*off += most > 0;
		*different += most > 1;
	}
}

static const char *const s_modeNames[] = {"off", "CPU", "GPU"};

static void TestScenes()
{
	std::mt19937 rng(7);
	std::uniform_real_distribution<double> unit(-1, 1);
	u32 worst = 0;
	for (u32 n = 0; n < 24; n++)
	{
		const double pitch = unit(rng) * 80 * RAD, yaw = unit(rng) * 180 * RAD, sx = 0.7 + n % 3 * 0.4;
		const View view = MakeView(pitch, yaw, sx, sx * 1.6);
		s_params = Params(view, pitch);
		s_params.baseX = (int)rng();
		s_params.baseY = (int)rng();
		s_params.yawPerCount = (float)(-0.0066 * 1.5 * RAD);
		s_params.pitchPerCount = n % 2 ? s_params.yawPerCount : -s_params.yawPerCount;
		s_params.addYaw = n % 3 == 1 ? 0.03f : 0.0f;  // and a turn besides the mouse's
		s_params.addPitch = n % 3 == 1 ? -0.02f : 0.0f;
		const int dx = (int)(unit(rng) * 800), dy = (int)(unit(rng) * 400);
		const Picture off = DrawLatched(view, n, CAMERA_LATCH_OFF, false);
		const double latePitch = fmin(fmax(pitch + dy * (double)s_params.pitchPerCount + s_params.addPitch, -85 * RAD), 85 * RAD);
		Scene real(MakeView(latePitch, yaw + dx * (double)s_params.yawPerCount + s_params.addYaw, sx, sx * 1.6));
		s_mode = CAMERA_LATCH_OFF;
		DrawScene(real, view, n);
		EndFrame();
		const Picture turned = Pixels();
		u32 different, any;
		Compare(off, turned, &different, &any);
		CHECK(different > 5000, "scene %u: the turn hardly shows (%u pixels)", n, different);
		for (int mode = CAMERA_LATCH_CPU; mode <= CAMERA_LATCH_GPU; mode++)
			for (int flushes = 0; flushes < 2; flushes++)
			{
				// nothing moved: the frame as it is
				s_mouse[0] = s_params.baseX;
				s_mouse[1] = s_params.baseY;
				Report(s_mouse[0], s_mouse[1]);
				const Picture still = DrawLatched(view, n, (CameraLatchMode)mode, flushes);
				CHECK(still == off || n % 3 == 1, "scene %u, %s, %s: not the frame without the latch", n, s_modeNames[mode], flushes ? "in parts" : "whole");
				s_mouse[0] = (int)((unsigned)s_params.baseX + (unsigned)dx);
				s_mouse[1] = (int)((unsigned)s_params.baseY + (unsigned)dy);
				Report(s_mouse[0], s_mouse[1]);
				const Picture late = DrawLatched(view, n, (CameraLatchMode)mode, flushes);
				Compare(late, turned, &different, &any);
				worst = std::max(worst, different);
				// where an edge falls between two pixels the last bit of a position can decide
				CHECK(different < SIZE * SIZE / 1000, "scene %u, %s, %s: %u pixels aren't the turned camera's", n, s_modeNames[mode],
					flushes ? "in parts" : "whole", different);
			}
	}
	printf("scenes: 24, each late four ways; at most %u of %u pixels differ from the turned camera's\n", worst, SIZE * SIZE);
}

// When the mouse is read: the CPU's as the frame is submitted, the GPU's as it gets to the scene, and once a frame.
static void TestWhen()
{
	const View view = MakeView(0.1, 0.5, 1, 1.6);
	s_params = Params(view, 0.1);
	s_params.yawPerCount = s_params.pitchPerCount = 0.0005f;
	const auto truth = [&](int x, int y)
	{
		s_mouse[0] = x;
		s_mouse[1] = y;
		return DrawLatched(view, 5, CAMERA_LATCH_CPU, false);
	};
	const Picture early = truth(100, 20), late = truth(-60, 50);
	CHECK(early != late, "the two movements look alike");
	u32 different, any;

	// the CPU's: what came while the frame was recorded counts, and what comes between its parts doesn't
	s_mode = CAMERA_LATCH_CPU;
	s_mouse[0] = 100, s_mouse[1] = 20;
	{
		Scene scene(view);
		DrawScene(scene, view, 5);
		s_mouse[0] = -60, s_mouse[1] = 50;
		s_mouseReads = 0;
		EndFrame();
		CHECK(Pixels() == late && s_mouseReads == 1, "a movement before the submission is left out (%d reads)", s_mouseReads);
	}

	// the GPU's: it is held before the frame, which is submitted, and then the mouse moves

	VkSemaphoreTypeCreateInfo type = {VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
	type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
	VkSemaphoreCreateInfo info = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &type};
	VkSemaphore gate;
	CHECK(vk.CreateSemaphore(gfxVk.device, &info, nullptr, &gate) == VK_SUCCESS, "a semaphore");
	const auto signal = (PFN_vkSignalSemaphore)vk.GetDeviceProcAddr(gfxVk.device, "vkSignalSemaphore");
	for (int torn = 0; torn < 2; torn++)
	{
		vk.DeviceWaitIdle(gfxVk.device);
		VkSemaphoreSubmitInfo wait = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
		wait.semaphore = gate;
		wait.value = torn + 1;
		wait.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
		// the scene's own barrier waits for this one's commands, which wait for the gate
		VkCommandBuffer first = VkCommands();
		vk.CmdFillBuffer(first, s_readback.buffer, 0, 16, 0);
		VkRecording()->EndPass();
		CHECK(vk.EndCommandBuffer(first) == VK_SUCCESS, "end");
		VkCommandBufferSubmitInfo commands = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
		commands.commandBuffer = first;
		VkSubmitInfo2 submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
		submit.waitSemaphoreInfoCount = submit.commandBufferInfoCount = 1;
		submit.pWaitSemaphoreInfos = &wait;
		submit.pCommandBufferInfos = &commands;
		CHECK(GfxVk_Submit(&submit, VK_NULL_HANDLE) == VK_SUCCESS, "submit");
		GfxVkFrame *frame = &gfxVk.frames[gfxVk.frame];
		VkCommandBufferAllocateInfo allocate = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
		allocate.commandPool = frame->pool;
		allocate.commandBufferCount = 1;
		CHECK(vk.AllocateCommandBuffers(gfxVk.device, &allocate, &frame->cmd) == VK_SUCCESS, "a command buffer");
		VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
		vk.BeginCommandBuffer(frame->cmd, &begin);
		s_cmd = frame->cmd;
		s_device.Continue(s_cmd);

		s_mode = CAMERA_LATCH_GPU;
		s_mouse[0] = 100, s_mouse[1] = 20;
		Report(100, 20);
		Scene scene(view);
		DrawScene(scene, view, 5);
		EndFrame();
		Report(-60, 50, torn != 0);  // half a record: the counts at the submission
		VkSemaphoreSignalInfo open = {VK_STRUCTURE_TYPE_SEMAPHORE_SIGNAL_INFO};
		open.semaphore = gate;
		open.value = torn + 1;
		CHECK(signal(gfxVk.device, &open) == VK_SUCCESS, "signal");
		const Picture got = Pixels();
		Compare(got, torn ? early : late, &different, &any);
		CHECK(different < SIZE * SIZE / 1000, "%s: %u pixels", torn ? "a torn record" : "a report after the submission", different);
		Compare(got, torn ? late : early, &different, &any);
		CHECK(different > 1000, "the two movements can't be told apart");
	}
	vk.DestroySemaphore(gfxVk.device, gate, nullptr);

	// in parts: the first decides for all
	for (int mode = CAMERA_LATCH_CPU; mode <= CAMERA_LATCH_GPU; mode++)
	{
		s_mode = (CameraLatchMode)mode;
		s_mouse[0] = 100, s_mouse[1] = 20;
		Report(100, 20);
		Scene scene(view);
		std::mt19937 rng(3);
		VkLatch_BeginScene(nullptr, &scene.viewParms);
		States(LESS_EQUAL);
		const std::vector<Vertex> shape = Shape(rng, 40);
		Matrix ahead = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {90, 40, 0, 1}}};
		scene.world = ahead;
		scene.Usual();
		scene.Draw(s_shaders.depthOnly, shape, false);
		Flush();
		vk.DeviceWaitIdle(gfxVk.device);
		s_mouse[0] = -60, s_mouse[1] = 50;
		Report(-60, 50);
		States(EQUAL);
		scene.world.m[3][0] += 1;  // through the registers again, in new blocks
		scene.Usual();
		scene.world = ahead;
		scene.Usual();
		scene.Draw(s_shaders.usual, shape);
		EndFrame();
		u32 covered = 0;
		for (u32 pixel : Pixels())
			covered += pixel != 0;
		CHECK(covered > 1000, "%s: the second part's camera is another (%u pixels pass)", s_modeNames[mode], covered);
	}
	printf("when: the submission, the GPU's arrival, once a frame\n");
}

// What turns and what doesn't, by what the engine says of the matrix.
static void TestKinds()
{
	GfxViewParms ours = {}, other = {};
	GfxCmdBufSourceState source = {};
	source.viewMode = 1;
	source.viewParms3D = &ours;
	CHECK(!VkLatch_MatrixKind(&source, VIEW_PROJECTION + 2, 0, 4), "turned without a scene");
	vkLatch.viewParms = &ours;
	const u32 clip = VKLATCH_CAMERA | CAMERA_LATCH_CLIP, inverse = VKLATCH_CAMERA | CAMERA_LATCH_INVERSE_CLIP,
		eye = VKLATCH_CAMERA | CAMERA_LATCH_VIEW, mixed = VKLATCH_MIXED;
	const u32 none[4] = {}, toClip[4] = {clip, inverse | mixed, clip | mixed, inverse}, toView[4] = {eye, eye | mixed, eye | mixed, eye};
	// view, projection, view projection, shadow lookup, outdoor lookup, then world, world view, world view projection thrice
	const u32 *const expected[14] = {toView, none, toClip, none, none, none, toView, toClip, none, toView, toClip, none, toView, toClip};
	for (u32 code = 0; code < 0x54 + 56; code++)
	{
		const u32 want = code < 0x54 ? 0 : expected[(code - 0x54) / 4][code & 3];
		CHECK(VkLatch_MatrixKind(&source, code, 0, 4) == want, "code constant %x: %u, not %u", code,
			VkLatch_MatrixKind(&source, code, 0, 4), want);
	}
	CHECK(VkLatch_MatrixKind(&source, WORLD_VIEW + 1, 0, 3) && !VkLatch_MatrixKind(&source, WORLD_VIEW + 1, 0, 2)
		&& !VkLatch_MatrixKind(&source, VIEW_PROJECTION + 2, 0, 3) && !VkLatch_MatrixKind(&source, VIEW_PROJECTION + 2, 1, 4)
		&& VkLatch_MatrixKind(&source, WORLD_VIEW + 3, 1, 1), "parts of a matrix");
	source.depthHackFlags = 2;
	CHECK(!VkLatch_MatrixKind(&source, VIEW_PROJECTION + 2, 0, 4), "the weapon turned");
	source.depthHackFlags = 0;
	source.viewMode = 2;
	CHECK(!VkLatch_MatrixKind(&source, VIEW_PROJECTION + 2, 0, 4), "something flat turned");
	source.viewMode = 3;
	CHECK(!VkLatch_MatrixKind(&source, VIEW_PROJECTION + 2, 0, 4), "clip space turned");
	source.viewMode = 1;
	source.viewParms3D = &other;
	CHECK(!VkLatch_MatrixKind(&source, VIEW_PROJECTION + 2, 0, 4), "another camera turned");
	vkLatch = {};

	// the sprites on the player's weapon, by the mark in front of their indices
	static GfxBackEndData data;
	static unsigned short indices[2][64];
	for (int i = 0; i < 2; i++)
	{
		data.mesh[i].indices = indices[i];
		data.mesh[i].totalIndexCount = 64;
		memcpy(indices[i] + 12, CAMERA_LATCH_WEAPON_MARK, sizeof(CAMERA_LATCH_WEAPON_MARK));
		for (int at = 0; at <= 64; at++)
			CHECK(VkLatch_IsWeaponSprite(&data, indices[i] + at) == (at == 16), "mesh %d, index %d", i, at);
	}
}

int main()
{
	TestArithmetic();
	TestKinds();
	if (!StartVulkan())
		return 1;
	VkLatch_Start();
	CHECK(VkLatch_Available() && s_live, "the latch didn't start: %s", gfxVk.error);
	s_color = MakeTarget(0x15, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
	s_depth = MakeTarget(0x4B, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT);
	gfxRenderTargets[1].color = (IDirect3DSurface9 *)&s_color;
	gfxRenderTargets[1].depthStencil = (IDirect3DSurface9 *)&s_depth;
	gfxCmdBufState.renderTargetId = 1;
	CHECK(GfxVkBuffer_Create(&s_readback, SIZE * SIZE * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true), "readback");
	MakeShaders();
	MakeMesh();
	TestScenes();
	TestWhen();
	printf("with HDR, the second image compared too:\n");
	gfxVk.wideTargets = true;
	CHECK(GfxVkBuffer_Create(&s_wideReadback, SIZE * SIZE * 8, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true), "readback");
	CHECK(GfxVkWide_Attach(VkRecording(), &s_color.image), "a second image: %s", gfxVk.error);
	EndFrame();
	CHECK(Pixels().size() == 2 * SIZE * SIZE, "no second image");
	TestScenes();
	TestWhen();
	GfxVk_WaitIdle();
	VkLatch_Stop();
	CHECK(!VkLatch_Available() && !s_live, "the latch goes on");
	GfxVkPipelines_Shutdown();
	VkDraw_Shutdown();
	GfxVkImage_Destroy(&s_color.image);
	GfxVkImage_Destroy(&s_depth.image);
	GfxVkBuffer_Destroy(&s_readback);
	GfxVkBuffer_Destroy(&s_wideReadback);
	GfxVkWide_Shutdown();
	GfxVkBuffer_Destroy(&s_mesh.buffer);
	GfxVkBuffer_Destroy(&s_indices.buffer);
	return Finish("late latch");
}
