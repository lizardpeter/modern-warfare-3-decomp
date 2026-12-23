// sources: vk_frame.cpp vk_copies.cpp vk_queries.cpp rb_query.cpp
// Direct3D 9's queries (engine.h) on the GPU: exact sample counts over everything a query may span, and what a program that
// polls sees and when.
#include <pthread.h>

#include "gfx_copy.h"
#include "textures.h"
#include "gfx_d3d/rb_backend.h"

enum { W = 64, H = 64 };
static VkTexture *s_color, *s_depth;

static long Data(VkQuery *query, u32 *value, u32 flags)
{
	*value = 0xCCCCCCCC;
	return VkQuery_GetData(query, value, 4, flags);
}

static void Expect(VkQuery *query, u32 want, const char *what)
{
	u32 value;
	long hr;
	u32 polls = 0;
	while ((hr = Data(query, &value, 1)) == 1 && polls++ < 100000000)
		;
	CHECK(hr == 0 && value == want, "%s: %ld, %u samples, not %u", what, hr, value, want);
}

static void Square(int x, int y, int size, float z = 0.5f, bool depthTest = false)
{
	DrawRect(W, H, (float)x, (float)y, (float)(x + size), (float)(y + size), z, 0xFFFFFFFF, depthTest);
}

static void Targets(VkTexture *color, VkTexture *depth)
{
	VkTargets_SetDepthStencil(nullptr);
	VkTargets_SetColor(0, color, W, H);
	VkTargets_SetDepthStencil(depth);
}

static void TestCounts()
{
	VkQuery *a = VkQuery_Create(9), *b = VkQuery_Create(9), *c = VkQuery_Create(9);
	u32 value;
	CHECK(Data(a, &value, 0) == 0 && value == 0, "a query never issued: %u", value);
	Targets(s_color, s_depth);
	VkTargets_Clear(3, nullptr, 0, 0, 1.0f, 0, false);

	Square(0, 0, 10);
	VkQuery_Issue(a, 2);
	Square(3, 3, 16);
	VkQuery_Issue(a, 1);
	Square(0, 0, 10);
	Expect(a, 256, "one square");
	Expect(a, 256, "asked again");

	VkQuery_Issue(a, 2);
	VkQuery_Issue(a, 1);
	Expect(a, 0, "nothing drawn");

	// what the depth test and the scissor reject isn't counted
	Square(0, 0, 8, 0.25f, true);
	VkQuery_Issue(a, 2);
	Square(0, 0, 16, 0.5f, true);
	VkTargets_SetScissorTest(true);
	VkTargets_SetScissor(40, 40, 3, 2);
	Square(32, 32, 16);
	VkTargets_SetScissorTest(false);
	VkQuery_Issue(a, 1);
	Expect(a, 256 - 64 + 6, "depth and scissor");

	// two open at once, overlapping; one inside another; begun and ended in the middle of passes
	VkQuery_Issue(a, 2);
	Square(0, 0, 2);
	VkQuery_Issue(b, 2);
	Square(0, 0, 3);
	VkQuery_Issue(c, 2);
	Square(0, 0, 4);
	VkQuery_Issue(c, 1);
	Square(0, 0, 5);
	VkQuery_Issue(a, 1);
	Square(0, 0, 6);
	VkQuery_Issue(b, 1);
	Square(0, 0, 7);
	Expect(a, 4 + 9 + 16 + 25, "a of a, b, c");
	Expect(b, 9 + 16 + 25 + 36, "b of a, b, c");
	Expect(c, 16, "c of a, b, c");

	// across render passes, with clears, copies and read backs between, none of which counts
	VkTexture *other = Texture(W, H, 0x15, 1), *bits = Texture(W, H, 0x16, 1), *many = Texture(W, H, 0x15, 1, 4);
	VkQuery_Issue(a, 2);
	Square(0, 0, 10);
	Targets(other, nullptr);
	Square(0, 0, 9);
	VkTargets_Clear(1, nullptr, 0, 0x11223344, 0, 0, false);
	Square(0, 0, 8);
	const RECT part = {0, 0, 32, 32};
	CHECK(VkTexture_StretchRect(other, &part, bits, nullptr, 2), "a copy");
	CHECK(VkTexture_StretchRect(bits, nullptr, other, &part, 2), "a copy that is drawn");
	Targets(s_color, s_depth);
	VkTargets_Clear(7 & ~4, nullptr, 0, 0, 1.0f, 0, false);
	Pixels(other);  // submits the first half
	Square(0, 0, 7);
	VkQuery_Issue(a, 1);
	Expect(a, 100 + 81 + 64 + 49, "across passes");
	// a clear inside a pass ends the stretch being counted, as some drivers clear by drawing (this one doesn't)
	const u32 used = gfxVk.frames[gfxVk.frame].occlusionUsed, passes = VkRecording()->renderPasses;
	VkQuery_Issue(a, 2);
	Square(0, 0, 4);
	VkTargets_Clear(1, &part, 1, 0, 0, 0, false);
	Square(0, 0, 4);
	VkQuery_Issue(a, 1);
	CHECK(gfxVk.frames[gfxVk.frame].occlusionUsed == used + 2 && VkRecording()->renderPasses <= passes + 1,
		"%u stretches in %u passes", gfxVk.frames[gfxVk.frame].occlusionUsed - used, VkRecording()->renderPasses - passes);
	Expect(a, 32, "around a clear");
	// each sample counts
	Targets(many, nullptr);
	VkQuery_Issue(b, 2);
	Square(8, 8, 16);
	VkQuery_Issue(b, 1);
	Expect(b, 4 * 256, "4 samples");
	Targets(s_color, s_depth);

	// begun again: only the new count
	VkQuery_Issue(a, 2);
	Square(0, 0, 20);
	VkQuery_Issue(a, 2);
	Square(0, 0, 3);
	VkQuery_Issue(a, 1);
	VkQuery_Issue(a, 1);  // an end without a begin changes nothing
	Expect(a, 9, "begun twice");

	// over the ends of frames, more of them than there are slots
	VkQuery_Issue(a, 2);
	u32 want = 0;
	for (int i = 1; i <= 7; i++)
	{
		Square(0, 0, i);
		want += i * i;
		if (i == 3)
		{
			VkQuery_Issue(b, 2);
			Square(0, 0, 12);
			want += 144;
			VkQuery_Issue(b, 1);
		}
		VkFrame_Submit();
		CHECK(Data(a, &value, 0) == 1, "a query still counting has a result");
	}
	VkQuery_Issue(a, 1);
	Expect(a, want, "seven frames");
	Expect(b, 144, "read frames later");

	// results nobody reads for a long time, while the slots are used again and again
	VkQuery_Issue(a, 2);
	Square(0, 0, 11);
	VkQuery_Issue(a, 1);
	for (int i = 0; i < 9; i++)
	{
		VkQuery_Issue(b, 2);
		Square(0, 0, 20 + i);
		VkQuery_Issue(b, 1);
		VkFrame_Submit();
	}
	Expect(a, 121, "read nine frames later");
	Expect(b, 28 * 28, "the last of nine");

	// many segments: more than one read of the results takes
	VkQuery_Issue(a, 2);
	u32 sum = 0;
	for (int i = 0; i < 100; i++)
	{
		const int size = 1 + i % 7 + i / 50;
		VkQuery_Issue(b, 2);
		Square(0, 0, size);
		VkQuery_Issue(b, 1);
		sum += size * size;
	}
	VkQuery_Issue(a, 1);
	Expect(a, sum, "a hundred segments");
	Expect(b, 9, "the last of them");

	// freed while counting, and the others go on
	VkQuery_Issue(a, 2);
	VkQuery_Issue(b, 2);
	Square(0, 0, 2);
	VkQuery_Release(b);
	Square(0, 0, 3);
	VkQuery_Issue(a, 1);
	Expect(a, 13, "beside one that was freed");
	VkQuery_Release(a);
	VkQuery_Release(c);
	for (VkTexture *texture : {other, bits, many})
		VkTexture_Release(texture);
}

struct Poll
{
	VkQuery *query;
	long result;
	u32 value;
};

static void *PollElsewhere(void *arg)
{
	Poll *poll = (Poll *)arg;
	poll->result = Data(poll->query, &poll->value, 1);
	return nullptr;
}

static long FromAnotherThread(VkQuery *query, u32 *value)
{
	Poll poll = {query, 0, 0};
	pthread_t thread;
	pthread_create(&thread, nullptr, PollElsewhere, &poll);
	pthread_join(thread, nullptr);
	*value = poll.value;
	return poll.result;
}

static void TestPolling()
{
	u32 value;
	CHECK(!VkQuery_Create(7), "a query type the game doesn't use");
	VkQuery *event = VkQuery_Create(8), *count = VkQuery_Create(9);
	CHECK(Data(event, &value, 0) == 0 && value == 1, "an event never issued");
	// in the frame being recorded: never done without a flush, however long the GPU has
	Targets(s_color, s_depth);
	VkQuery_Issue(count, 2);
	Square(0, 0, 4);
	VkQuery_Issue(count, 1);
	VkQuery_Issue(event, 1);
	const u64 frame = gfxVk.frameNumber;
	vk.DeviceWaitIdle(gfxVk.device);
	CHECK(Data(event, &value, 0) == 1 && value == 0xCCCCCCCC && Data(count, &value, 0) == 1, "done before the GPU was given it");
	// nor by another thread, which can't give away what this one records
	const u64 position = GfxVk_Position();
	CHECK(FromAnotherThread(event, &value) == 1 && GfxVk_Position() == position, "another thread flushed the frame");
	CHECK(VkQuery_GetData(event, nullptr, 0, 1) == 0 || GfxVk_Position() == position + 1, "a flush gave nothing to the GPU");
	vk.DeviceWaitIdle(gfxVk.device);
	CHECK(GfxVk_Position() == position + 1 && gfxVk.frameNumber == frame, "one flush, in the same frame");
	CHECK(Data(event, &value, 0) == 0 && value == 1 && Data(count, &value, 0) == 0 && value == 16, "after the flush: %u", value);
	CHECK(GfxVk_Position() == position + 1, "a query that is done flushed again");
	CHECK(FromAnotherThread(event, &value) == 0 && value == 1, "another thread sees it done");
	// the frame's drawing went on in it
	Square(0, 0, 5);
	CHECK(Pixels(s_color)[4 * W + 4] == 0xFFFFFFFF, "drawing after a flush");

	// after the frame's end an event is about the frame, and starts none
	Square(0, 0, 5);
	VkFrame_Submit();
	const u64 number = gfxVk.frameNumber;
	VkQuery_Issue(event, 1);
	while (Data(event, &value, 1) == 1)
		;
	CHECK(gfxVk.frameNumber == number && !VkFrame_Holds(GfxVk_Position()), "an event started a frame");

	// a part of the data; a frame that ends does as well as a flush
	VkQuery_Issue(count, 2);
	Square(0, 0, 20);
	VkQuery_Issue(count, 1);
	VkFrame_Submit();
	vk.DeviceWaitIdle(gfxVk.device);
	unsigned short part[2] = {0, 0x7777};
	CHECK(VkQuery_GetData(count, part, 2, 0) == 0 && part[0] == 400 && part[1] == 0x7777, "two bytes of it: %u", part[0]);
	VkQuery_Release(event);
	VkQuery_Release(count);
}

// ---- the engine's functions --------------------------------------------------------------------------------
GfxCmdBufState gfxCmdBufState;
GfxCmdBufSourceState gfxCmdBufSourceState;
OcclusionQuery occlusionQueryArray[16];
int data_14418F0CC;
Material *data_144431AE8;
const float colorWhite[4] = {1, 1, 1, 1};
static float s_square[4];
static int s_locks, s_sleeps;
void Sys_EnterCriticalSection(int section) { s_locks += section; }
void Sys_LeaveCriticalSection(int section) { s_locks -= section; }
extern "C" void Sleep(DWORD) { s_sleeps++; }
void R_Set2D(GfxCmdBufSourceState *) {}
void R_ClearScreen(IDirect3DDevice9 *, unsigned char what, const float *, float depth, unsigned char stencil, const GfxViewport *)
{
	VkTargets_Clear(what, nullptr, 0, 0xFFFFFFFF, depth, stencil, false);
}
void RB_DrawStretchPic(Material *, float x, float y, float w, float h, float, float, float, float, unsigned int, int)
{
	const float rect[4] = {x, y, w, h};
	memcpy(s_square, rect, sizeof(rect));
	data_14418F0CC = 4;
}
void RB_EndTessSurface()
{
	if (data_14418F0CC)
		DrawRect(W, H, s_square[0], s_square[1], s_square[0] + s_square[2], s_square[1] + s_square[3], 0.5f, 0xFFFFFFFF, true);
	data_14418F0CC = 0;
}
extern "C" unsigned int Vk_RB_CalcSunSpriteSamples();
extern "C" void Vk_sub_1401B7110();

static void TestEngine()
{
	CHECK(Vk_RB_CalcSunSpriteSamples() == 0, "samples without a query");
	occlusionQueryArray[3].issued[1] = true;
	Vk_sub_1401B7110();
	CHECK(s_locks == 0 && !occlusionQueryArray[3].issued[1] && occlusionQueryArray[15].query[1], "the queries' slots");
	for (u32 samples = 1; samples <= 4; samples *= 4)
	{
		VkTexture *color = Texture(W, H, 0x15, 1, samples), *depth = Texture(W, H, 0x4B, 2, samples);
		Targets(color, depth);
		VkTargets_Clear(2, nullptr, 0, 0, 0.0f, 0, false);  // which it must clear itself, or all is hidden
		s_square[2] = s_square[3] = 9;
		data_14418F0CC = 4;  // a batch still to be drawn, not to be counted
		const u32 got = Vk_RB_CalcSunSpriteSamples();
		// The square touches the viewport's edge, which lies half a pixel in (Direct3D 9's pixel centres): a driver that clips
		// there exactly, as this one, leaves out the samples in the outer half of the first row and column. Graphics cards
		// clip far outside and keep whole pixels.
		CHECK(got == 256 * samples || (samples == 4 && got == 31 * 31), "the sun's square is %u samples at %u a pixel", got, samples);
		VkTexture_Release(color);
		VkTexture_Release(depth);
	}
	for (OcclusionQuery &pair : occlusionQueryArray)
		for (IDirect3DQuery9 *query : pair.query)
			VkQuery_Release(VkQueryOf(query));
}

int main()
{
	if (!StartVulkan())
		return 1;
	CHECK(gfxVk.enabled.occlusionQueryPrecise, "this driver doesn't count exactly");
	MakeDrawing();
	s_color = Texture(W, H, 0x15, 1);
	s_depth = Texture(W, H, 0x50, 2);
	TestCounts();
	TestPolling();
	TestEngine();
	VkTexture_Release(s_color);
	VkTexture_Release(s_depth);
	VkRenderer_WaitIdle();
	FreeDrawing();
	GfxVkCopy_Shutdown();
	GfxVkPipelines_Shutdown();
	return Finish("queries");
}
