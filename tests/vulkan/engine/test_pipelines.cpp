// sources: vk_draw.cpp vk_state.cpp vk_pipelines.cpp
// Pipelines made ahead (vk_pipeline.cpp, vk_pipelines.cpp): from what materials can be drawn with, from the list of an
// earlier run, never twice, and never more than its own waited for; and the files, whole, damaged and foreign.
//
// "A run of the game" here is Vulkan started, programs loaded, draws, everything stopped; the files stay. The driver's
// vkCreateGraphicsPipelines goes through a stand-in that counts, and can be slow or fail.
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>

#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "check.h"
#include "gfx_d3d/d3d9_vertex_element.h"
#include "gfx_d3d/r_draw_staticmodel.h"
#include "gfx_d3d/r_image.h"
#include "gfx_d3d/r_init.h"
#include "qcommon/dvar.h"
#include "universal/q_shared.h"
#include "gfx_wide.h"
#include "vk_pipelines.h"
#include "vk_platform.h"
#include "../sm3_asm.cpp"

// ---- the exe's side ------------------------------------------------------------------------------------------------
GfxRenderTarget gfxRenderTargets[17];
GfxCmdBufState gfxCmdBufState;
DxGlobals dx;
unsigned int s_decodeSamplerFilterState[32];
unsigned int data_144432698 = 16, data_14443269C = 4;
bool g_slopeScaleDepthBias = true;
static dvar_t s_scale, s_bias, s_biasMult, s_threads, s_wait;
const dvar_t *r_polygonOffsetScale = &s_scale, *r_polygonOffsetBias = &s_bias, *r_polygonOffsetBiasMult = &s_biasMult;
void R_Set3D(GfxCmdBufSourceState *) {}
void R_GetViewport(const GfxCmdBufSourceState *, GfxViewport *) {}
void R_SetViewport(GfxCmdBufState *, const GfxViewport *) {}
void R_UpdateViewport(GfxCmdBufSourceState *, const GfxViewport *) {}
const dvar_t *Dvar_RegisterInt(const char *name, int value, int, int, unsigned int, const char *)
{
	dvar_t *dvar = strstr(name, "Threads") ? &s_threads : &s_wait;
	dvar->current.integer = value;
	return dvar;
}

static std::string s_error;
void Com_Error(errorParm_t, const char *format, ...)
{
	char text[512];
	va_list args;
	va_start(args, format);
	vsnprintf(text, sizeof(text), format, args);
	va_end(args);
	s_error = text;
}

static std::vector<Material *> s_materials;  // of the zone that is loaded
static GfxWorld *s_world;                    // and its map
void DB_EnumXAssets_FastFile(int type, void (*func)(void *, void *), void *data, bool)
{
	CHECK(type == 5 || type == 21, "assets of type %d", type);
	if (type == 21)
	{
		if (s_world)
			func(s_world, data);
		return;
	}
	for (Material *material : s_materials)
		func(material, data);
}

extern "C" void Vk_R_InitCmdBufState(GfxCmdBufState *state);
extern "C" void Vk_R_ChangeState_0(GfxCmdBufState *state, unsigned int stateBits0);
extern "C" void Vk_R_ChangeState_1(GfxCmdBufState *state, unsigned int stateBits1);
extern const char *hostFolder;
extern unsigned int hostHurries, hostAllocDelay;

// ---- the driver --------------------------------------------------------------------------------------------------------
static PFN_vkCreateGraphicsPipelines s_create;
static std::atomic<u32> s_created, s_slow;    // how many, and the milliseconds each takes on top
static std::atomic<bool> s_failing;
static VKAPI_ATTR VkResult VKAPI_CALL CreatePipelines(VkDevice device, VkPipelineCache cache, uint32_t count,
	const VkGraphicsPipelineCreateInfo *infos, const VkAllocationCallbacks *allocator, VkPipeline *pipelines)
{
	s_created++;
	if (s_slow)
		usleep(s_slow * 1000);
	if (s_failing)
		return VK_ERROR_OUT_OF_DEVICE_MEMORY;
	return s_create(device, cache, count, infos, allocator, pipelines);
}

// ---- a run -------------------------------------------------------------------------------------------------------------
enum { SIZE = 16 };
static GfxDevice s_device;
static VkCommandBuffer s_cmd;
static u32 s_target;                   // what the frame draws to
static VkTexture s_color[5];           // back buffer (and scene), one sample, float z, none, shadow map's
static VkTexture s_depth[3];           // the scene's, one sample's, the shadow map
static VkTexture s_plain, s_scene;     // textures: one like any other, the scene resolved
static GfxCmdBufState *const s_state = &gfxCmdBufState;

static void SetTargets()
{
	const GfxRenderTarget *target = &gfxRenderTargets[s_target];
	VkTexture *color = VkTextureOf(target->color), *depth = VkTextureOf(target->depthStencil);
	GfxVkImage *images[1] = {color ? &color->image : nullptr};
	s_device.SetRenderTargets(color && color->image.image ? 1 : 0, images, depth ? &depth->image : nullptr);
}

GfxDevice *VkRecording()
{
	if (!s_cmd)
	{
		s_cmd = GfxVk_BeginFrame();
		s_device.Begin(s_cmd);
		SetTargets();
		const int full[4] = {0, 0, SIZE, SIZE};
		s_device.SetViewport(full, 0, 1);
		s_device.SetScissor(full);
	}
	return &s_device;
}

static void EndFrame()
{
	if (!s_cmd)
		return;
	s_device.End();
	s_cmd = VK_NULL_HANDLE;
	CHECK(GfxVk_EndFrame(), "end frame: %s", gfxVk.error);
}

void VkTexture_Release(VkTexture *texture)
{
	texture->references--;
}

static VkTexture MakeTexture(u32 d3dFormat, u32 samples, u32 usage)
{
	VkTexture texture = {};
	texture.d3dFormat = d3dFormat;
	texture.references = 1;
	CHECK(GfxVkD3d9_Format(d3dFormat, &texture.format), "format %x", d3dFormat);
	GfxVkImageParms parms = {};
	parms.format = texture.format.format;
	parms.width = parms.height = SIZE;
	parms.depth = parms.mipLevels = parms.arrayLayers = 1;
	parms.samples = (VkSampleCountFlagBits)samples;
	parms.components = texture.format.components;
	parms.usage = usage | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	if (usage & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)
		parms.srgbTargetFormat = texture.format.srgbFormat;
	CHECK(GfxVkImage_Create(&texture.image, &parms), "image: %s", gfxVk.error);
	return texture;
}

static void SetTarget(u32 id, VkTexture *color, VkTexture *depth)
{
	gfxRenderTargets[id].color = (IDirect3DSurface9 *)color;
	gfxRenderTargets[id].depthStencil = (IDirect3DSurface9 *)depth;
}

static void ExpectNoError(const char *when)
{
	CHECK(s_error.empty(), "%s: %s", when, s_error.c_str());
	s_error.clear();
}

static bool s_hdr;                     // the run shows HDR
static void ShowHdr()
{
	gfxVk.wideTargets = true;
	for (VkTexture *target : {&s_color[0], &s_color[1], &s_scene})
		CHECK(GfxVkWide_Attach(VkRecording(), &target->image), "a second image: %s", gfxVk.error);
}

static bool Start(u32 samples = 1, u32 threads = 2)
{
	if (!StartVulkan())
	{
		s_failures++;
		return false;
	}
	s_create = vk.CreateGraphicsPipelines;
	vk.CreateGraphicsPipelines = CreatePipelines;
	s_created = 0;
	const u32 drawn = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, depth = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
	s_color[0] = MakeTexture(0x15, samples, drawn);
	s_color[1] = MakeTexture(0x15, 1, drawn);
	s_color[2] = MakeTexture(0x72, 1, drawn);
	s_color[3] = {};                   // Direct3D's 'NULL' format
	s_depth[0] = MakeTexture(0x4B, samples, depth);
	s_depth[1] = MakeTexture(0x4B, 1, depth);
	s_depth[2] = MakeTexture(0x4B, 1, depth | VK_IMAGE_USAGE_SAMPLED_BIT);
	s_plain = MakeTexture(0x15, 1, VK_IMAGE_USAGE_SAMPLED_BIT);
	s_scene = MakeTexture(0x15, 1, drawn | VK_IMAGE_USAGE_SAMPLED_BIT);
	memset(gfxRenderTargets, 0, sizeof(gfxRenderTargets));
	SetTarget(1, &s_color[0], &s_depth[0]);
	SetTarget(2, &s_color[0], &s_depth[0]);
	SetTarget(5, &s_color[2], &s_depth[1]);
	SetTarget(6, &s_color[1], &s_depth[1]);
	SetTarget(10, &s_color[3], &s_depth[2]);
	Vk_R_InitCmdBufState(s_state);
	VkPipelines_RegisterDvars();
	s_threads.current.integer = (int)threads;
	VkPipelines_Start(samples, s_hdr);
	if (s_hdr)
		ShowHdr();
	return true;
}

static void Stop()
{
	EndFrame();
	GfxVk_WaitIdle();
	VkDraw_Shutdown();
	GfxVkPipelines_Shutdown();
	for (VkTexture &texture : s_color)
		if (texture.image.image)
			GfxVkImage_Destroy(&texture.image);
	for (VkTexture &texture : s_depth)
		GfxVkImage_Destroy(&texture.image);
	GfxVkImage_Destroy(&s_plain.image);
	GfxVkImage_Destroy(&s_scene.image);
	GfxVkWide_Shutdown();
	GfxVkD3d9_Shutdown();
	GfxVk_Shutdown();
}

static bool WaitUntilMade(u32 milliseconds = 20000)
{
	const double start = GfxVkPlatform_Milliseconds();
	while (GfxVkPipelines_Pending(GFXVK_URGENCIES))
	{
		if (GfxVkPlatform_Milliseconds() - start > milliseconds)
			return false;
		usleep(1000);
	}
	return true;
}

// ---- programs, and draws with them ----------------------------------------------------------------------------------------
static void *Load(GfxVkStage stage, const std::string &text)
{
	std::string error;
	const std::vector<u32> tokens = Sm3_Assemble(text.c_str(), &error);
	CHECK(!tokens.empty(), "%s: %s", text.c_str(), error.c_str());
	return VkShader_Create(stage, tokens.data(), (u32)tokens.size(), "a test's shader");
}

static const char s_vsText[] = "vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_position o0\ndcl_texcoord0 o1\nadd o0, v0, c3\nmov o1, v1\n";
static std::string PsText(u32 n)
{
	return "ps_3_0\ndcl_texcoord0 v0\ndcl_2d s2\ndef c1, 0." + std::to_string(1000 + n) + ", 0, 0, 1\ntexld r0, v0, s2\nadd oC0, r0, c1\n";
}

struct Programs
{
	MaterialVertexShader vs;
	std::vector<MaterialPixelShader> ps;
	const GfxVkVertexLayout *layouts[2];
};
static Programs s_programs;

static void LoadPrograms(u32 count)
{
	static const D3DVERTEXELEMENT9 elements[2][3] = {{{0, 0, 3, 0, 0, 0}, {0, 16, 3, 0, 5, 0}, {0xFF, 0, 17, 0, 0, 0}},
		{{0, 0, 3, 0, 0, 0}, {0, 16, 1, 0, 5, 0}, {0xFF, 0, 17, 0, 0, 0}}};
	s_programs.vs = {"vertices", (IDirect3DVertexShader9 *)Load(GFXVK_VS, s_vsText), {}};
	s_programs.ps.clear();
	for (u32 i = 0; i < count; i++)
		s_programs.ps.push_back({"pixels", (IDirect3DPixelShader9 *)Load(GFXVK_PS, PsText(i)), {}});
	for (u32 i = 0; i < 2; i++)
		s_programs.layouts[i] = VkLayout_Create(elements[i]);
}

static void Prepare(const MaterialVertexShader *vs, const MaterialPixelShader *ps, const GfxVkVertexLayout *layout, u32 target,
	u32 bits0, u32 bits1)
{
	if (s_target != target)
	{
		s_target = target;
		if (s_cmd)
			SetTargets();
	}
	s_state->renderTargetId = (int)target;
	s_state->prim.vertexDecl = (IDirect3DVertexDeclaration9 *)layout;
	s_state->vertexShader = vs;
	s_state->pixelShader = ps;
	Vk_R_ChangeState_0(s_state, bits0);
	s_state->refStateBits[0] = bits0;
	Vk_R_ChangeState_1(s_state, bits1);
	s_state->refStateBits[1] = bits1;
}

static void DrawWith(const MaterialVertexShader *vs, const MaterialPixelShader *ps, const GfxVkVertexLayout *layout, u32 target,
	u32 bits0, u32 bits1)
{
	Prepare(vs, ps, layout, target, bits0, bits1);
	static const float vertices[3][8] = {{-1, -1, 0.5f, 1}, {1, -1, 0.5f, 1}, {-1, 1, 0.5f, 1}};
	VkDraw_Up(&s_state->prim, 4, 1, vertices, 32);
}

enum : u32 { PLAIN = 0x18004800, NO_DEPTH = 2, SRGB = 0x40000000, BLEND_ADD = 0x122, ALPHA_GE_128 = 0x3000 };

static void DrawPlain(u32 program, u32 bits0 = PLAIN, u32 bits1 = NO_DEPTH)
{
	DrawWith(&s_programs.vs, &s_programs.ps[program], s_programs.layouts[0], 1, bits0, bits1);
}

static void ExpectDraws(u32 byDraws, u32 taken, u32 waited, const char *what)
{
	const GfxVkPipelineStats *stats = &gfxVkPipelineStats;
	CHECK(stats->byDraws == byDraws && stats->taken == taken && stats->waited == waited,
		"%s: %u made by draws, %u taken from the queue, %u waited for; expected %u, %u, %u", what, stats->byDraws, stats->taken,
		stats->waited, byDraws, taken, waited);
	ExpectNoError(what);
}

// ---- the list and the cache from run to run ---------------------------------------------------------------------------------
static std::string s_folder;

static std::vector<u8> ReadAll(const char *name)
{
	u64 size = 0;
	u8 *data = (u8 *)GfxVkPlatform_ReadFile(name, 1u << 30, &size);
	std::vector<u8> bytes(data, data + (data ? size : 0));
	GfxVkPlatform_Free(data);
	return bytes;
}

static void WriteAll(const char *name, const std::vector<u8> &bytes)
{
	CHECK(GfxVkPlatform_WriteFile(name, bytes.data(), bytes.size()), "writing %s", name);
}

enum { HEADER = 24, ENTRY = 280, RUN_AT = 264, CHECK_AT = 276 };  // the list's file (docs/vulkan.md)

static void DrawEveryWay()
{
	for (u32 i = 0; i < 4; i++)
	{
		DrawPlain(i);
		DrawPlain(i, PLAIN | BLEND_ADD);
		DrawPlain(i, PLAIN | BLEND_ADD | SRGB);
		DrawPlain(i, (PLAIN & ~0x800u) | ALPHA_GE_128);
		DrawPlain(i, PLAIN, 0xD);      // the depth test isn't part of a pipeline
		DrawPlain(i, PLAIN | 0x8000);  // nor is culling
		DrawWith(&s_programs.vs, &s_programs.ps[i], s_programs.layouts[1], 5, PLAIN, 0xD);
	}
	DrawWith(&s_programs.vs, nullptr, s_programs.layouts[0], 10, PLAIN, 0xD);
}
enum { WAYS = 4 * 5 + 1 };

static void TestRuns()
{
	if (!Start())
		return;
	LoadPrograms(4);
	DrawEveryWay();
	ExpectDraws(WAYS, 0, 0, "the first run");
	DrawEveryWay();
	ExpectDraws(WAYS, 0, 0, "drawn again");
	// a depth texture another shader left on a sampler these don't read makes no other pipeline
	const std::string other = "ps_3_0\ndcl_texcoord0 v0\ndcl_2d s3\ntexld oC0, v0, s3\n";
	const MaterialPixelShader reads = {"reads s3", (IDirect3DPixelShader9 *)Load(GFXVK_PS, other), {}};
	VkState_SetTexture(3, (IDirect3DBaseTexture9 *)&s_depth[2]);
	DrawWith(&s_programs.vs, &reads, s_programs.layouts[0], 1, PLAIN, NO_DEPTH);
	DrawPlain(0);
	VkState_SetTexture(3, nullptr);
	ExpectDraws(WAYS + 1, 0, 0, "after a shader with a depth texture");
	CHECK(gfxVkPipelineStats.drawn == WAYS + 1 && s_created == WAYS + 1, "drawn %u, made %u", gfxVkPipelineStats.drawn, s_created.load());
	Stop();
	std::vector<u8> list = ReadAll("pipelines.bin");
	CHECK(list.size() == HEADER + (WAYS + 1) * ENTRY, "the list has %zu bytes", list.size());

	// The second run: made as the programs load, whatever their order, and before any draw.
	if (!Start())
		return;
	CHECK(!GfxVkPipelines_Count(), "%u made with nothing loaded", GfxVkPipelines_Count());
	LoadPrograms(3);
	CHECK(WaitUntilMade(), "they are never made");
	CHECK(s_created == WAYS - 5, "%u made without the fourth program", s_created.load());
	LoadPrograms(4);
	CHECK(WaitUntilMade(), "they are never made");
	CHECK(s_created == WAYS && gfxVkPipelineStats.ahead == WAYS, "%u made in the second run", s_created.load());
	DrawEveryWay();
	ExpectDraws(0, 0, 0, "the second run");
	Stop();
	CHECK(ReadAll("pipelines.bin").size() == list.size(), "the list grew");

	// Another number of samples: what was drawn with the last isn't made for it.
	if (!Start(4))
		return;
	LoadPrograms(4);
	CHECK(WaitUntilMade(), "they are never made");
	const u32 once = s_created;
	CHECK(once == WAYS, "%u made for one sample", once);
	DrawPlain(0);
	ExpectDraws(1, 0, 0, "four samples");
	Stop();
	if (!Start())
		return;
	LoadPrograms(4);
	CHECK(WaitUntilMade(), "they are never made");
	CHECK(s_created == WAYS, "%u made with a list for two settings", s_created.load());
	Stop();
	printf("runs: %u pipelines, none made by a draw of the second run\n", (u32)WAYS);
}

// With HDR on, the draws on the scene's targets have pipelines of their own (gfx_wide.h). Each run makes those of the way it
// shows, and the others when that changes.
static void TestHdrRuns()
{
	enum { SHARED = 5 };               // float z's and the shadow map's
	const auto start = [](bool hdr) {
		s_hdr = hdr;
		return Start();
	};
	unlink((s_folder + "/pipelines.bin").c_str());
	if (!start(true))
		return;
	LoadPrograms(4);
	DrawEveryWay();
	const u32 ways = gfxVkPipelineStats.byDraws;
	CHECK(ways >= WAYS && ways <= WAYS + 1, "%u made by draws", ways);
	Stop();
	const auto run = [&](bool hdr, u32 made, const char *what) {
		if (!start(hdr))
			return;
		LoadPrograms(4);
		CHECK(WaitUntilMade(), "they are never made");
		CHECK(gfxVkPipelineStats.ahead == made, "%s: %u made ahead, expected %u", what, gfxVkPipelineStats.ahead, made);
	};
	run(true, WAYS, "a second run with HDR");
	const u32 before = gfxVkPipelineStats.byDraws;
	DrawEveryWay();
	CHECK(gfxVkPipelineStats.byDraws == before, "%u made by draws of the second run", gfxVkPipelineStats.byDraws - before);
	Stop();
	run(false, 0, "without HDR, what was only drawn with it");
	DrawEveryWay();
	ExpectDraws(WAYS, 0, 0, "the first run without HDR");
	Stop();
	run(false, WAYS, "the second run without HDR");
	VkPipelines_SetHdr(false);
	CHECK(!GfxVkPipelines_Pending(GFXVK_URGENCIES), "asked again for nothing new");
	VkPipelines_SetHdr(true);          // while it runs: float z's and the shadow map's are there already
	CHECK(WaitUntilMade(), "they are never made");
	CHECK(gfxVkPipelineStats.ahead == 2 * WAYS - SHARED, "HDR goes on: %u made ahead", gfxVkPipelineStats.ahead);
	ShowHdr();
	const u32 own = gfxVkPipelineStats.byDraws;
	EndFrame();
	DrawEveryWay();
	CHECK(gfxVkPipelineStats.byDraws == own, "%u made by draws after HDR went on", gfxVkPipelineStats.byDraws - own);
	Stop();
	s_hdr = false;
	ExpectNoError("HDR");
	printf("HDR: %u pipelines of %u are others, made ahead as it goes on\n", (u32)(WAYS - SHARED), (u32)WAYS);
}

static u32 CheckSum(const u8 *data, u32 size)
{
	u32 hash = 2166136261u;
	for (u32 i = 0; i < size; i++)
		hash = (hash ^ data[i]) * 16777619u;
	return hash;
}

static void Seal(std::vector<u8> *list, u32 entry)
{
	u8 *at = list->data() + HEADER + entry * ENTRY;
	const u32 check = CheckSum(at, CHECK_AT);
	memcpy(at + CHECK_AT, &check, 4);
}

// A run that only loads: how many pipelines the list as it is gives.
static u32 MadeFrom(const std::vector<u8> &list)
{
	WriteAll("pipelines.bin", list);
	if (!Start())
		return ~0u;
	LoadPrograms(4);
	CHECK(WaitUntilMade(), "they are never made");
	const u32 made = s_created;
	DrawPlain(0);
	ExpectNoError("a draw after a damaged list");
	Stop();
	return made;
}

static void TestDamagedLists(const std::vector<u8> &good)
{
	const u32 entries = (u32)(good.size() - HEADER) / ENTRY;
	const u32 all = MadeFrom(good);
	CHECK(all >= WAYS && all <= entries, "%u made from the whole list", all);
	const auto expect = [&](std::vector<u8> list, u32 made, const char *what) {
		const u32 got = MadeFrom(list);
		CHECK(got == made, "%s: %u made, expected %u", what, got, made);
	};
	std::vector<u8> list = good;
	list.resize(HEADER + 3 * ENTRY + 100);
	expect(list, 3, "cut off in its fourth entry");
	expect(std::vector<u8>(good.begin(), good.begin() + 10), 0, "cut off in its header");
	expect({}, 0, "empty");
	list = good;
	list[HEADER + 2 * ENTRY + 60] ^= 1;  // still a pipeline: red is written or isn't
	expect(list, all - 1, "a damaged entry");
	list = good;
	list[0] = 'X';
	expect(list, 0, "another program's file");
	list = good;
	list[8]++;
	expect(list, 0, "another version");
	list = good;
	memset(list.data() + 20, 0xFF, 4);
	expect(list, all, "a count beyond the file's end");

	// Whole by its checks, and nonsense all the same: every word of an entry in turn set to values it can't have. None may
	// reach the driver (the validation layer watches), and those next to it are still made.
	for (u32 word = 8; word < 64; word++)
	{
		const u32 nonsense[2] = {0xFFFFFFFF, 0x7FFF0021};
		list = good;
		for (u32 k = 0; k < 2; k++)
		{
			memcpy(list.data() + HEADER + k * ENTRY + word * 4, &nonsense[k], 4);
			Seal(&list, k);
		}
		if (word % 4 == s_folder.size() % 4)  // a quarter of them is enough for one run of the tests
		{
			const u32 made = MadeFrom(list);
			CHECK(made >= all - 2 && made <= all, "nonsense in word %u: %u made of %u", word, made, all);
		}
	}
	printf("damaged lists: read as far as they are whole\n");
}

// A full list: the entry not drawn for longest goes.
static void TestFullList(const std::vector<u8> &good)
{
	enum { MOST = 8192 };
	std::vector<u8> list(good.begin(), good.begin() + HEADER);
	const u32 count = MOST, run = 100;
	memcpy(list.data() + 16, &run, 4);
	memcpy(list.data() + 20, &count, 4);
	list.resize(HEADER + MOST * ENTRY);
	for (u32 i = 0; i < MOST; i++)
	{
		u8 *entry = list.data() + HEADER + i * ENTRY;
		memcpy(entry, good.data() + HEADER, ENTRY);
		const u64 program = 0x1234567800000000ull + i;  // of a map that isn't loaded
		memcpy(entry, &program, 8);
		const u32 last = i == 77 ? 3 : 50 + i % 7;
		memcpy(entry + RUN_AT, &last, 4);
		Seal(&list, i);
	}
	WriteAll("pipelines.bin", list);
	if (!Start())
		return;
	LoadPrograms(1);
	DrawPlain(0);
	Stop();
	const std::vector<u8> now = ReadAll("pipelines.bin");
	u32 changed = 0, at = 0;
	for (u32 i = 0; now.size() == list.size() && i < MOST; i++)
		if (memcmp(now.data() + HEADER + i * ENTRY, list.data() + HEADER + i * ENTRY, ENTRY))
			changed++, at = i;
	CHECK(changed == 1 && at == 77, "%u entries of a full list replaced, the last at %u (%zu bytes)", changed, at, now.size());
	printf("a full list: the oldest entry makes room\n");
}

static std::string CacheName()
{
	char name[64];
	snprintf(name, sizeof(name), "driver_%08x_%08x.bin", gfxVk.properties.vendorID, gfxVk.properties.deviceID);
	return name;
}

enum { HEADER_ONLY = 32, ADDED = 1001 };
static PFN_vkCreatePipelineCache s_createCache;
static size_t s_cacheGiven;
static VKAPI_ATTR VkResult VKAPI_CALL CreateCache(VkDevice device, const VkPipelineCacheCreateInfo *info,
	const VkAllocationCallbacks *allocator, VkPipelineCache *cache)
{
	s_cacheGiven = info->initialDataSize;
	VkPipelineCacheCreateInfo own = *info;
	own.initialDataSize = own.initialDataSize ? HEADER_ONLY : 0;
	return s_createCache(device, &own, allocator, cache);
}

// Mesa's software driver has nothing to put into its cache but the header; this one adds something.
static PFN_vkGetPipelineCacheData s_getCache;
static VKAPI_ATTR VkResult VKAPI_CALL GetCache(VkDevice device, VkPipelineCache cache, size_t *size, void *data)
{
	size_t header = HEADER_ONLY;
	const VkResult result = s_getCache(device, cache, &header, data);
	if (data)
		memset((u8 *)data + HEADER_ONLY, 0x5A, ADDED);
	*size = HEADER_ONLY + ADDED;
	return result < 0 ? result : VK_SUCCESS;
}

static void TestDriverCache()
{
	if (!Start())
		return;
	s_getCache = vk.GetPipelineCacheData;
	vk.GetPipelineCacheData = GetCache;
	LoadPrograms(4);
	DrawEveryWay();
	const std::string name = CacheName();
	Stop();
	const std::vector<u8> good = ReadAll(name.c_str());
	CHECK(good.size() == 40 + HEADER_ONLY + ADDED, "the driver's cache has %zu bytes", good.size());
	const auto given = [&](const std::vector<u8> &file) {
		WriteAll(name.c_str(), file);
		if (!StartVulkan())
			return (size_t)0;
		s_createCache = vk.CreatePipelineCache;
		vk.CreatePipelineCache = CreateCache;
		VkPipelines_Start(1, false);
		VkDraw_Shutdown();
		GfxVkPipelines_Shutdown();
		GfxVk_Shutdown();
		return s_cacheGiven;
	};
	const auto expect = [&](std::vector<u8> file, bool used, const char *what) {
		const size_t size = given(file);
		CHECK(size == (used ? good.size() - 40 : 0), "%s: %zu bytes given to the driver", what, size);
	};
	expect(good, true, "the last run's cache");
	std::vector<u8> file = good;
	file.back() ^= 1;
	expect(file, false, "a damaged cache");
	file = good;
	file.resize(file.size() - 7);
	expect(file, false, "a cut off cache");
	file.resize(20);
	expect(file, false, "a cache cut off in its header");
	file = good;
	file[12]++;
	expect(file, false, "another driver version's cache");
	file = good;
	file[0]++;
	expect(file, false, "not a cache");
	printf("the driver's cache: %zu bytes, given back only whole and to the same driver\n", good.size() - 40);
}

// ---- the queue --------------------------------------------------------------------------------------------------------------
static void TestQueue()
{
	unlink((s_folder + "/pipelines.bin").c_str());
	enum { COUNT = 24, SLOW = 30 };  // milliseconds
	if (!Start())
		return;
	LoadPrograms(COUNT);
	for (u32 i = 0; i < COUNT; i++)
		DrawPlain(i);
	Stop();

	// Everything queued, one slow thread: a draw takes what it needs from the queue's end, and waits for that alone.
	s_slow = SLOW;
	if (!Start(1, 1))
		return;
	LoadPrograms(COUNT);
	double start = GfxVkPlatform_Milliseconds();
	const u32 before = GfxVkPipelines_Pending(GFXVK_URGENCIES);
	DrawPlain(COUNT - 1);
	double took = GfxVkPlatform_Milliseconds() - start;
	CHECK(before > COUNT / 2 && GfxVkPipelines_Pending(GFXVK_URGENCIES) >= before - 4, "%u and %u waiting around the draw", before,
		GfxVkPipelines_Pending(GFXVK_URGENCIES));
	CHECK(took >= SLOW && took < SLOW * 4, "a draw waited %g ms for a pipeline of %u", took, (u32)SLOW);
	ExpectDraws(0, 1, 0, "one taken from the queue");
	// One that is being made: found by asking for each until a draw had to wait.
	const u32 hurries = hostHurries;
	for (u32 i = 0; i < COUNT && !gfxVkPipelineStats.waited; i++)
		DrawPlain(i);
	CHECK(gfxVkPipelineStats.waited == 1 && hostHurries == hurries + 1, "waited for %u, hurried %u", gfxVkPipelineStats.waited,
		hostHurries - hurries);
	CHECK(gfxVkPipelineStats.longestDrawMs >= SLOW && gfxVkPipelineStats.longestDrawMs < SLOW * 4, "the longest wait: %g ms",
		gfxVkPipelineStats.longestDrawMs);
	CHECK(WaitUntilMade(), "they are never made");
	for (u32 i = 0; i < COUNT; i++)
		DrawPlain(i);
	CHECK(s_created == COUNT && !gfxVkPipelineStats.byDraws, "%u pipelines made for %u", s_created.load(), (u32)COUNT);
	ExpectNoError("draws from the queue");
	Stop();

	// The loading screen's end: held while there is something to make, but not for longer than the setting says.
	if (!Start(1, 1))
		return;
	CHECK(!VkPipelines_HoldLoading(), "held for nothing");
	LoadPrograms(COUNT);
	s_wait.current.integer = 100;
	start = GfxVkPlatform_Milliseconds();
	u32 asked = 0;
	while (VkPipelines_HoldLoading())
	{
		asked++;
		usleep(2000);
	}
	took = GfxVkPlatform_Milliseconds() - start;
	CHECK(asked && took >= 95 && took < 300, "held for %g ms", took);
	CHECK(GfxVkPipelines_Pending(GFXVK_URGENCIES), "all made: the test's numbers are wrong");
	s_wait.current.integer = 20000;
	asked = 0;
	while (VkPipelines_HoldLoading())
	{
		asked++;
		usleep(2000);
	}
	CHECK(asked && !GfxVkPipelines_Pending(GFXVK_URGENCIES), "%u left though there was time", GfxVkPipelines_Pending(GFXVK_URGENCIES));
	s_wait.current.integer = 0;
	CHECK(!VkPipelines_HoldLoading(), "held with the setting at 0");
	// Asked for again as more urgent, one moves forward: of six the last is made first, or after the one begun already.
	static VkPipelineRecord record;
	GfxVkPipelines_Visit([](const GfxVkPipeline *pipeline, void *) { VkPipelineRecord_From(pipeline, &record); }, nullptr);
	GfxVkPipelineKey key;
	GfxVkPipelineParts parts;
	for (u32 i = 0; i < 7; i++)
	{
		record.blend.colorWriteMask = i < 6 ? i + 1 : 6;
		CHECK(VkPipelineRecord_Resolve(&record, &key, &parts) && GfxVkPipeline_Queue(&key, &parts, i < 6 ? 2 : 0), "%u", i);
	}
	while (GfxVkPipelines_Pending(GFXVK_URGENCIES) > 4)
		usleep(1000);
	const u32 late = gfxVkPipelineStats.taken + gfxVkPipelineStats.waited;
	CHECK(GfxVkPipeline_Get(&key, &parts) && gfxVkPipelineStats.taken + gfxVkPipelineStats.waited == late, "asked for first, made last");
	Stop();
	s_slow = 0;

	// A driver that fails ahead of time says so when it is drawn with.
	if (!Start(1, 1))
		return;
	s_failing = true;
	LoadPrograms(1);
	CHECK(WaitUntilMade(), "failed ones stay in the queue");
	DrawPlain(0);
	CHECK(s_error.find("couldn't be made") != std::string::npos, "a pipeline that failed: %s", s_error.c_str());
	s_error.clear();
	s_failing = false;
	Stop();

	// In a match the other threads stop.
	s_slow = 5;
	if (!Start(1, 4))
		return;
	GfxVkPipelines_SetPace(GFXVK_PACE_PLAYING);
	usleep(20000);
	LoadPrograms(COUNT);
	start = GfxVkPlatform_Milliseconds();
	CHECK(WaitUntilMade(), "they are never made");
	took = GfxVkPlatform_Milliseconds() - start;
	CHECK(took > COUNT * 5 * 0.6, "%g ms for one thread", took);
	s_slow = 0;
	Stop();
	printf("the queue: nothing made twice, a draw waits for its own\n");
}

// Programs loaded and pipelines asked for by several threads, while draws use them.
static void TestThreads()
{
	enum { COUNT = 24, THREADS = 3 };
	if (!Start(1, 3))
		return;
	LoadPrograms(COUNT);
	const u32 known = s_created + GfxVkPipelines_Pending(GFXVK_URGENCIES);
	(void)known;
	static std::vector<VkPipelineRecord> records;
	static pthread_barrier_t together;
	pthread_barrier_init(&together, nullptr, THREADS);
	records.clear();
	CHECK(WaitUntilMade(), "they are never made");
	GfxVkPipelines_Visit([](const GfxVkPipeline *pipeline, void *) {
		VkPipelineRecord record;
		if (VkPipelineRecord_From(pipeline, &record))
			for (u32 write = 0; write < 8; write++)
			{
				record.blend.colorWriteMask = write + 1;
				records.push_back(record);
			}
	}, nullptr);
	const u32 before = s_created;
	hostAllocDelay = 300;
	pthread_t threads[THREADS];
	for (size_t t = 0; t < THREADS; t++)
		pthread_create(&threads[t], nullptr, [](void *which) -> void * {
			for (size_t i = 0; i < records.size(); i++)
			{
				GfxVkPipelineKey key;
				GfxVkPipelineParts parts;
				const bool known = VkPipelineRecord_Resolve(&records[i], &key, &parts);
				pthread_barrier_wait(&together);  // so that they ask for the same one at the same time
				if (!known || !GfxVkPipeline_Queue(&key, &parts, (u32)(size_t)which))
					__atomic_add_fetch(&s_failures, 1, __ATOMIC_RELAXED);
			}
			return nullptr;
		}, (void *)t);
	u32 random = 1;
	for (u32 i = 0; i < 400; i++)
	{
		random = random * 1103515245 + 12345;
		const u32 write = random >> 16 & 7;
		// colour and alpha writes: masks 7, 8 and 15 are the ones state words can say
		DrawPlain((random >> 8) % COUNT, (PLAIN & ~0x18000000u) | (write & 1 ? 0x8000000 : 0) | 0x10000000);
	}
	for (pthread_t thread : threads)
		pthread_join(thread, nullptr);
	hostAllocDelay = 0;
	CHECK(WaitUntilMade(), "they are never made");
	const u32 count = GfxVkPipelines_Count();
	static std::vector<GfxVkPipelineKey> keys;
	keys.clear();
	GfxVkPipelines_Visit([](const GfxVkPipeline *pipeline, void *) { keys.push_back(pipeline->key); }, nullptr);
	for (size_t i = 0; i < keys.size(); i++)
		for (size_t k = 0; k < i; k++)
			CHECK(memcmp(&keys[i], &keys[k], sizeof(keys[i])), "the same pipeline twice");
	CHECK(keys.size() == count, "%zu in the table of %u", keys.size(), count);
	CHECK(s_created == count, "%u made for %u different ones (%u at first)", s_created.load(), count, before);
	ExpectNoError("draws while others ask");
	Stop();
	printf("threads: %u pipelines asked for by %u threads and by draws at once\n", count, (u32)THREADS);
}

// ---- the materials ------------------------------------------------------------------------------------------------------------
// A material of a zone, drawn as the engine draws its techniques (docs/vulkan.md has the table): nothing may be left for a
// draw to make.
struct Draw { u32 type, vertexType, target; };
struct Case { const char *name; bool layered; std::vector<Draw> draws; };

static void TestMaterials(u32 samples, bool hdr)
{
	s_hdr = hdr;
	unlink((s_folder + "/pipelines.bin").c_str());
	if (!Start(samples, 2))
		return;
	const std::vector<Case> cases = {
		{"wc/wall", false, {{0, 2, 2}, {1, 2, 5}, {2, 2, 10}, {9, 2, 2}, {10, 2, 2}, {13, 2, 2}, {17, 2, 2}, {41, 2, 2}, {51, 2, 2}}},
		{"wc/layered", true, {{1, 5, 5}, {9, 5, 2}, {24, 5, 2}}},
		{"mc/crate", false, {{0, 1, 2}, {1, 1, 5}, {1, 15, 5}, {2, 1, 10}, {2, 15, 10}, {9, 1, 2}, {15, 1, 2}, {25, 15, 2}, {40, 15, 2}}},
		{"m/shadowcaster", false, {{1, 1, 5}, {1, 2, 5}, {2, 1, 10}, {2, 2, 10}, {2, 15, 10}, {9, 1, 2}}},
		{"gfx_smoke", false, {{5, 1, 2}, {6, 1, 2}, {5, 0, 2}, {5, 14, 2}, {8, 1, 2}}},
		{"white", false, {{4, 0, 1}, {4, 0, 6}}},
		{"shadowclear", false, {{4, 0, 5}}},
	};
	const auto readsScene = [](u32 type) { return type == 17 || type == 4 || type == 5; };
	const u32 states[4][2] = {{PLAIN | SRGB, 0xD}, {PLAIN | SRGB | BLEND_ADD, 0xC}, {(PLAIN & ~0x800u) | ALPHA_GE_128 | SRGB, 0xD},
		{0x18124812, 0x30 | 0xD}};
	GfxStateBits table[4];
	for (u32 i = 0; i < 4; i++)
		memcpy(table[i].loadBits, states[i], 8);
	// every vertex type has a layout of its own, so that the wrong one shows
	MaterialVertexDeclaration declaration = {};
	for (u32 type = 0; type < 16; type++)
	{
		const D3DVERTEXELEMENT9 elements[] = {{0, 0, 3, 0, 0, 0},
			{0, (unsigned short)(type & 4 ? 24 : 16), (unsigned char)(type & 4 ? 1 : 3), 0, 5, 0},
			{(unsigned char)(type >> 3), (unsigned short)((type & 3) * 4), 4, 0, 10, 0}, {0xFF, 0, 17, 0, 0, 0}};
		declaration.routing.decl[type] = (IDirect3DVertexDeclaration9 *)VkLayout_Create(elements);
	}
	LoadPrograms(1);
	std::vector<MaterialPixelShader> pixels;
	for (u32 i = 0; i < 54; i++)
		pixels.push_back({"pixels", (IDirect3DPixelShader9 *)Load(GFXVK_PS, PsText(100 + i)), {}});
	MaterialShaderArgument shadow = {};
	shadow.type = MTL_ARG_CODE_PIXEL_SAMPLER;
	shadow.dest = 2;
	shadow.u.nameHash = 6;             // the sun's shadow map
	MaterialShaderArgument resolved = shadow;
	resolved.u.nameHash = 10;          // the scene, resolved
	MaterialTechnique techniques[2][54] = {};
	MaterialTechniqueSet sets[3] = {}, remapped[3] = {};
	static const char *const names[2] = {"a_technique", "build_floatz_clear"};
	for (u32 i = 0; i < 2; i++)
		for (u32 type = 0; type < 54; type++)
		{
			MaterialTechnique *technique = &techniques[i][type];
			technique->name = names[i];
			technique->passCount = 1;
			MaterialPass *pass = &technique->passArray[0];
			pass->vertexDecl = &declaration;
			pass->vertexShader = &s_programs.vs;
			pass->pixelShader = &pixels[type];
			pass->stableArgCount = type == 13 || readsScene(type);
			pass->args = type == 13 ? &shadow : &resolved;
		}
	std::vector<Material> materials(cases.size() * 4);
	MaterialTechnique layered[54];
	memcpy(layered, techniques[0], sizeof(layered));
	for (u32 type = 0; type < 54; type++)
	{
		layered[type].flags = 0x20;
		sets[0].techniques[type] = nullptr;       // the set a material names isn't the one it is drawn with
		remapped[0].techniques[type] = &techniques[0][type];
		remapped[1].techniques[type] = &layered[type];
		remapped[2].techniques[type] = &techniques[1][type];
	}
	remapped[0].techniques[10] = &techniques[0][2];  // one technique may serve several types, on different targets
	remapped[1].worldVertFormat = 3;
	for (u32 i = 0; i < 3; i++)
		sets[i].remappedTechniqueSet = &remapped[i];
	s_materials.clear();
	for (u32 c = 0; c < cases.size(); c++)
		for (u32 k = 0; k < 4; k++)
		{
			Material *material = &materials[c * 4 + k];
			material->name = cases[c].name;
			material->techniqueSet = &sets[cases[c].layered ? 1 : !strcmp(cases[c].name, "shadowclear") ? 2 : 0];
			memset(material->stateBitsEntry, 0xFF, sizeof(material->stateBitsEntry));
			for (const Draw &draw : cases[c].draws)
				material->stateBitsEntry[draw.type] = (u8)k;
			material->stateBitsTable = table;
			s_materials.push_back(material);
		}
	VkPipelines_ZoneLoaded();
	const u32 fewer = GfxVkPipelines_Count();  // this driver is a software one: without the rare ones
	gfxVk.properties.deviceType = VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
	VkPipelines_ZoneLoaded();
	CHECK(fewer && fewer < GfxVkPipelines_Count(), "%u for a software driver, %u for a graphics card", fewer, GfxVkPipelines_Count());
	CHECK(WaitUntilMade(), "they are never made");
	const u32 made = s_created;
	CHECK(made && made == GfxVkPipelines_Count(), "%u made of %u", made, GfxVkPipelines_Count());
	VkPipelines_ZoneLoaded();
	CHECK(made == GfxVkPipelines_Count(), "the same zone again: %u more", GfxVkPipelines_Count() - made);
	for (u32 c = 0; c < cases.size(); c++)
		for (u32 k = 0; k < 4; k++)
			for (const Draw &draw : cases[c].draws)
			{
				const u32 were = gfxVkPipelineStats.byDraws;
				VkState_SetTexture(2, (IDirect3DBaseTexture9 *)(draw.type == 13 ? &s_depth[2] : readsScene(draw.type) ? &s_scene : &s_plain));
				DrawWith(&s_programs.vs, &pixels[draw.type == 10 ? 2 : draw.type], VkLayoutOf(declaration.routing.decl[draw.vertexType]), draw.target,
					states[k][0], states[k][1]);
				CHECK(gfxVkPipelineStats.byDraws == were, "%s, state %u, technique %u, vertices %u, target %u wasn't made ahead",
					cases[c].name, k, draw.type, draw.vertexType, draw.target);
			}
	// A map with two crates and one smoke model: what the crates are drawn with at once is made too, nothing for the other.
	{
		static dvar_t setting;
		setting.current.enabled = true;
		Material *crate[3] = {&materials[8], nullptr, &materials[9]}, *smoke[1] = {&materials[16]};
		XModel models[2] = {};
		models[0].name = "crate";
		models[1].name = "smoke";
		for (XModel &model : models)
			model.numBones = model.numRootBones = 1;
		models[0].numsurfs = 3;
		models[1].numsurfs = 1;
		models[0].materialHandles = crate;
		models[1].materialHandles = smoke;
		GfxStaticModelDrawInst places[4] = {};
		places[0].model = places[2].model = &models[0];
		places[1].model = &models[1];
		GfxWorld map = {};
		map.smodelCount = 4;
		map.smodelDrawInsts = places;
		s_world = &map;
		r_vkModelInstancing = &setting;
		const u32 were = GfxVkPipelines_Count();
		VkPipelines_ZoneLoaded();
		CHECK(WaitUntilMade(), "they are never made");
		const u32 more = GfxVkPipelines_Count() - were;
		CHECK(more, "nothing made for models drawn at once");
		const VkEngineShader *vs = VkShaderOf(s_programs.vs.vs);
		CHECK(vs->instanced && VkShader_Find(vs->instanced->identity) == vs->instanced && VkShader_Find(vs->shader->identity) == vs->shader,
			"the variant isn't found by its identity");
		VkGeometryBuffer buffers[2] = {};  // vertices of zeros, and 0, 0, 0
		for (VkGeometryBuffer &buffer : buffers)
		{
			CHECK(GfxVkBuffer_Create(&buffer.buffer, 256, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT, true),
				"buffer: %s", gfxVk.error);
			memset(buffer.buffer.allocation.mapped, 0, 256);
			buffer.current = buffer.buffer.buffer;
		}
		for (u32 k = 0; k < 2; k++)
			for (const Draw &draw : cases[2].draws)
			{
				if (draw.vertexType != 1)
					continue;
				const u32 byDraws = gfxVkPipelineStats.byDraws;
				const u64 atOnce = vkDrawStats.models;
				VkState_SetTexture(2, (IDirect3DBaseTexture9 *)&s_plain);
				Prepare(&s_programs.vs, &pixels[draw.type], VkLayoutOf(declaration.routing.decl[1]), draw.target, states[k][0], states[k][1]);
				s_state->prim.indexBuffer = (IDirect3DIndexBuffer9 *)&buffers[1];
				s_state->prim.streams[0].vb = (IDirect3DVertexBuffer9 *)&buffers[0];
				VkDraw_ModelsBegin(&s_state->prim, 0, 1, 2);
				VkDraw_Model();
				VkDraw_Model();
				VkDraw_ModelsEnd();
				CHECK(vkDrawStats.models == atOnce + 2, "not drawn at once");
				CHECK(gfxVkPipelineStats.byDraws == byDraws, "crates at once, state %u, technique %u, target %u: not made ahead", k,
					draw.type, draw.target);
			}
		EndFrame();
		GfxVk_WaitIdle();
		for (VkGeometryBuffer &buffer : buffers)
			GfxVkBuffer_Destroy(&buffer.buffer);
		s_state->prim.indexBuffer = nullptr;
		s_state->prim.streams[0].vb = nullptr;
		setting.current.enabled = false;
		s_world = nullptr;
		r_vkModelInstancing = nullptr;
	}
	VkState_SetTexture(2, nullptr);
	ExpectNoError("materials");
	u32 kinds[4] = {};
	static u32 *s_kinds;
	s_kinds = kinds;
	GfxVkPipelines_Visit([](const GfxVkPipeline *pipeline, void *) { s_kinds[pipeline->key.wideDraw] += pipeline->drawn != 0; }, nullptr);
	CHECK(hdr ? kinds[1] && kinds[2] && kinds[3] : !(kinds[1] | kinds[2] | kinds[3]), "HDR %d: drawn with %u, %u, %u, %u", hdr, kinds[0],
		kinds[1], kinds[2], kinds[3]);
	const u32 drawn = gfxVkPipelineStats.drawn;
	// another zone, whose techniques lie where this one's did
	techniques[0][51].passArray[0].pixelShader = &pixels[53];
	VkPipelines_ZoneLoaded();
	CHECK(GfxVkPipelines_Count() > made, "nothing new for another zone's materials");
	Stop();
	s_materials.clear();
	s_hdr = false;
	printf("materials, %u sample(s)%s: %u pipelines made for %u drawn with\n", samples, hdr ? ", HDR" : "", made, drawn);
}

int main()
{
	char folder[] = "/tmp/vk_pipelines_XXXXXX";
	s_folder = mkdtemp(folder);
	hostFolder = s_folder.c_str();
	s_decodeSamplerFilterState[1] = 0x1101;
	s_target = 1;
	TestRuns();
	const std::vector<u8> list = ReadAll("pipelines.bin");
	if (!s_failures)
	{
		TestDamagedLists(list);
		TestFullList(list);
		TestDriverCache();
		TestQueue();
		TestThreads();
		TestHdrRuns();
		for (u32 samples : {1u, 4u})
		{
			TestMaterials(samples, false);
			TestMaterials(samples, true);
		}
	}
	hostFolder = nullptr;
	if (system(("rm -r " + s_folder).c_str()))
		s_failures++;
	printf("pipelines: %d failure(s)\n", s_failures);
	return s_failures != 0;
}
