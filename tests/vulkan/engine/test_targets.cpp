// sources: vk_frame.cpp vk_copies.cpp rb_state.cpp
// Render targets, viewport, scissor, clears and copies against a model of Direct3D 9's rules: each target is kept here as an
// array too, changed by the rule and compared with what the GPU has, every pixel.
#include <math.h>

#include "gfx_copy.h"
#include "textures.h"

// ---- the exe's side of rb_state.cpp ------------------------------------------------------------------------
GfxRenderTarget gfxRenderTargets[16];
static int s_set3d;
void R_Set3D(GfxCmdBufSourceState *source)
{
	source->viewMode = 1;
	s_set3d++;
}
GfxCmdBufState gfxCmdBufState;  // the exe's
extern "C" void Vk_R_SetViewport(GfxCmdBufState *state, const GfxViewport *viewport);
void sub_1401FF360(GfxCmdBufContext context)
{
	R_Set3D(context.source);
	Vk_R_SetViewport(context.state, &context.source->sceneViewport);
	context.source->viewportIsDirty = false;
}
extern "C" void Vk_R_HW_SetScissor(GfxCmdBufState *state, const GfxViewport *scissor);
extern "C" void Vk_R_HW_DisableScissor(GfxCmdBufState *state);
extern "C" void Vk_R_HW_EnableScissor2D(GfxCmdBufState *state, const GfxViewport *scissor);
extern "C" void Vk_R_HW_EnableScissor(GfxCmdBufContext context, const GfxViewport *scissor);
extern "C" void Vk_R_ChangeDepthRange(GfxCmdBufState *state, int depthRangeType);
extern "C" void Vk_R_SetRenderTarget(GfxCmdBufContext context, int newTargetId);

static u32 s_seed = 9;
static u32 Random(u32 below)
{
	s_seed = s_seed * 1664525 + 1013904223;
	return (s_seed >> 8) % below;
}

template <typename T>
static void Compare(const std::vector<T> &got, const std::vector<T> &want, u32 width, const char *what)
{
	u32 wrong = 0;
	for (size_t i = 0; i < want.size(); i++)
		if (got[i] != want[i] && !wrong++)
			CHECK(false, "%s: %zu, %zu is %08X, not %08X", what, i % width, i / width, (u32)got[i], (u32)want[i]);
	if (wrong > 1)
		printf("     (%u of %zu wrong)\n", wrong, want.size());
}

struct Rect { int x, y, w, h; };
static bool In(const Rect &r, int x, int y) { return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h; }

enum { W = 40, H = 32 };

// ---- clears ------------------------------------------------------------------------------------------------
static void TestClears()
{
	VkTexture *color = Texture(W, H, 0x15, 1), *second = Texture(W, H, 0x15, 1), *depth = Texture(W, H, 0x50, 2);
	VkTexture *stencil = Texture(W, H, 0x4B, 2);
	std::vector<u32> colors(W * H, 0), seconds(W * H, 0);
	std::vector<u16> depths(W * H, 65535);
	VkTargets_SetColor(0, color, W, H);
	VkTargets_SetColor(1, second, W, H);
	VkTargets_SetDepthStencil(depth);
	CHECK(VkTargets_Clear(3, nullptr, 0, 0, 1.0f, 0, false), "the first clear");
	for (int round = 0; round < 60; round++)
	{
		const bool both = round % 3 != 0;
		VkTargets_SetColor(1, both ? second : nullptr, W, H);
		Rect viewport = {(int)Random(W / 2), (int)Random(H / 2), 1 + (int)Random(W / 2), 1 + (int)Random(H / 2)};
		if (round % 4 == 0)
			viewport = {0, 0, W, H};
		const Rect scissor = {(int)Random(W) - 5, (int)Random(H) - 5, (int)Random(W), (int)Random(H)};
		const bool scissorTest = round & 1;
		VkTargets_SetViewport(viewport.x, viewport.y, viewport.w, viewport.h, 0.25f, 0.5f);  // a clear isn't moved by the depths
		VkTargets_SetScissorTest(scissorTest);
		VkTargets_SetScissor(scissor.x, scissor.y, scissor.w, scissor.h);
		RECT rects[40];
		const u32 count = round % 5 == 0 ? 0 : round % 7 == 0 ? 40 : 1 + Random(4);
		for (u32 i = 0; i < count; i++)
		{
			const int x = (int)Random(W + 10) - 10, y = (int)Random(H + 10) - 10;
			rects[i] = {x, y, x + (int)Random(count > 4 ? 6 : W) - 1, y + (int)Random(count > 4 ? 6 : H) - 1};
		}
		const u32 flags = 1 + Random(3), value = Random(0x1000000) | Random(256) << 24;
		const float z = (float)Random(65536) / 65535.0f;
		CHECK(VkTargets_Clear(flags, count ? rects : nullptr, count, value, z, 0, false), "clear %d", round);
		if (round % 6 == 5)
			VkFrame_Submit();  // the targets and rectangles hold over the frame's end
		for (int y = 0; y < H; y++)
		{
			for (int x = 0; x < W; x++)
			{
				bool inside = !count;
				for (u32 i = 0; i < count; i++)
					inside |= x >= rects[i].left && x < rects[i].right && y >= rects[i].top && y < rects[i].bottom;
				if (!inside || !In(viewport, x, y) || (scissorTest && !In(scissor, x, y)))
					continue;
				if (flags & 1)
					colors[y * W + x] = value;
				if (flags & 1 && both)
					seconds[y * W + x] = value;
				if (flags & 2)
					depths[y * W + x] = (u16)lroundf(z * 65535);
			}
		}
	}
	Compare(Pixels(color), colors, W, "the first target");
	Compare(Pixels(second), seconds, W, "the second target");
	const std::vector<u8> bytes = DepthBytes(depth, VK_IMAGE_ASPECT_DEPTH_BIT, 2);
	std::vector<u16> got(W * H);
	memcpy(got.data(), bytes.data(), bytes.size());
	Compare(got, depths, W, "the depth");

	// what isn't there can't be cleared, and then nothing is
	VkTargets_SetScissorTest(false);
	VkTargets_SetColor(1, nullptr, 0, 0);
	VkTargets_SetColor(0, color, W, H);  // and all of the target again
	CHECK(!VkTargets_Clear(1 | 2 | 4, nullptr, 0, 0x12345678, 0, 0, false), "a stencil that isn't there was cleared");
	VkTargets_SetDepthStencil(nullptr);
	CHECK(!VkTargets_Clear(1 | 2, nullptr, 0, 0x12345678, 0, 0, false), "a depth that isn't there was cleared");
	Compare(Pixels(color), colors, W, "after refused clears");

	// stencil and depth apart, out of range values
	VkTargets_SetDepthStencil(stencil);
	CHECK(VkTargets_Clear(6, nullptr, 0, 0, 7.0f, 0x1FF, false), "depth and stencil");
	const RECT half = {0, 0, W / 2, H};
	CHECK(VkTargets_Clear(4, &half, 1, 0, 0.0f, 0x55, false), "stencil alone");
	const RECT upper = {0, 0, W, H / 2};
	CHECK(VkTargets_Clear(2, &upper, 1, 0, -3.0f, 0, false), "depth alone");
	std::vector<u8> wantStencil(W * H);
	std::vector<u32> wantDepth(W * H), gotDepth(W * H);
	const bool d24 = stencil->image.format == VK_FORMAT_D24_UNORM_S8_UINT;
	for (int i = 0; i < W * H; i++)
	{
		wantStencil[i] = i % W < W / 2 ? 0x55 : 0xFF;
		wantDepth[i] = i / W < H / 2 ? 0 : d24 ? 0xFFFFFF : 0x3F800000;
	}
	Compare(DepthBytes(stencil, VK_IMAGE_ASPECT_STENCIL_BIT, 1), wantStencil, W, "the stencil");
	const std::vector<u8> depthBytes = DepthBytes(stencil, VK_IMAGE_ASPECT_DEPTH_BIT, 4);
	memcpy(gotDepth.data(), depthBytes.data(), depthBytes.size());
	for (u32 &d : gotDepth)
		d &= d24 ? 0xFFFFFF : 0xFFFFFFFF;
	Compare(gotDepth, wantDepth, W, "the depth beside a stencil");

	// sRGB writes convert the colour, not its alpha; the target's sRGB view in force changes nothing
	for (int view = 0; view < 2; view++)
	{
		VkRecording()->SetSrgbWrite(view);
		CHECK(VkTargets_Clear(1, nullptr, 0, 0x40102080, 0, 0, true), "an sRGB clear");
		const RECT corner = {0, 0, 3, 3};
		CHECK(VkTargets_Clear(1, &corner, 1, 0x40102080, 0, 0, false), "a clear that isn't");
		const auto srgb = [](int c) { return (u32)lround((1.055 * pow(c / 255.0, 1 / 2.4) - 0.055) * 255); };
		std::vector<u32> want(W * H, 0x40000000u | srgb(0x10) << 16 | srgb(0x20) << 8 | srgb(0x80));
		for (int y = 0; y < 3; y++)
			for (int x = 0; x < 3; x++)
				want[y * W + x] = 0x40102080;
		Compare(Pixels(color), want, W, view ? "sRGB with the sRGB view" : "sRGB");
		// and what the draws had set is still set after the clears
		DrawRect(W, H, 5, 5, 9, 9, 0, 0xFF102080);
		const u32 drawn = view ? 0xFF000000u | srgb(0x10) << 16 | srgb(0x20) << 8 | srgb(0x80) : 0xFF102080;
		CHECK(Pixels(color)[6 * W + 6] == drawn, "a draw after a clear stored %08X, not %08X", Pixels(color)[6 * W + 6], drawn);
	}
	VkRecording()->SetSrgbWrite(false);

	// a float target takes the colour's red as a number
	VkTexture *single = Texture(W, H, 0x72, 1);
	VkTargets_SetDepthStencil(nullptr);
	VkTargets_SetColor(0, single, W, H);
	VkTargets_Clear(1, nullptr, 0, 0xFF33FFFF, 0, 0, false);
	float red;
	const u32 bits = Pixels(single)[W + 1];
	memcpy(&red, &bits, 4);
	CHECK(fabsf(red - 0.2f) < 1e-6f, "R32F cleared to %f", red);
	for (VkTexture *texture : {color, second, depth, stencil, single})
		VkTexture_Release(texture);
}

// ---- what a draw reaches -----------------------------------------------------------------------------------
static void TestState()
{
	VkTexture *color = Texture(W, H, 0x15, 1), *depth = Texture(W, H, 0x50, 2);
	VkTargets_SetScissor(1, 1, 2, 2);
	VkTargets_SetColor(0, color, W, H);  // the scissor rectangle and the viewport become all of it
	VkTargets_SetScissorTest(true);
	VkTargets_Clear(1, nullptr, 0, 0xFF000000, 0, 0, false);
	std::vector<u32> want(W * H, 0xFF000000);
	Compare(Pixels(color), want, W, "the scissor rectangle after a new target");
	const auto fill = [&](Rect r, u32 value) {
		for (int y = 0; y < H; y++)
			for (int x = 0; x < W; x++)
				if (In(r, x, y))
					want[y * W + x] = value;
	};
	// a draw over all of the viewport, in frames that set nothing of their own
	const Vertex all[6] = {{-1, 1, 0.5f, 1, 1, 0, 0, 1}, {1, 1, 0.5f, 1, 1, 0, 0, 1}, {-1, -1, 0.5f, 1, 1, 0, 0, 1},
		{1, 1, 0.5f, 1, 1, 0, 0, 1}, {1, -1, 0.5f, 1, 1, 0, 0, 1}, {-1, -1, 0.5f, 1, 1, 0, 0, 1}};
	VkTargets_SetViewport(5, 4, 20, 16, 0, 1);
	VkTargets_SetScissor(9, 2, 100, 10);
	VkFrame_Submit();
	Draw(all, 6);
	fill({9, 4, 16, 8}, 0xFFFF0000);
	Compare(Pixels(color), want, W, "viewport and scissor from the frame before");
	VkTargets_SetScissorTest(false);
	Draw(all, 6);
	fill({5, 4, 20, 16}, 0xFFFF0000);
	Compare(Pixels(color), want, W, "the scissor test off");
	VkTargets_SetScissorTest(true);
	VkTargets_SetScissor(-10, -10, 5, 5);
	Draw(all, 6);
	VkTargets_SetScissor(3, 3, 0, 5);
	Draw(all, 6);
	VkTargets_SetScissorTest(false);
	VkTargets_SetViewport(5, 4, 0, 16, 0, 1);
	Draw(all, 6);
	Compare(Pixels(color), want, W, "rectangles with nothing in them");

	// Direct3D 9's pixel centres: a pixel whose whole coordinates are inside
	VkTargets_SetViewport(0, 0, W, H, 0, 1);
	const float x0 = 10.0f / W * 2 - 1, x1 = 13.0f / W * 2 - 1, y0 = 1 - 6.25f / H * 2, y1 = 1 - 8.75f / H * 2;
	const Vertex edge[6] = {{x0 + 0.01f, y0, 0, 1, 0, 1, 0, 1}, {x1 + 0.01f, y0, 0, 1, 0, 1, 0, 1}, {x0 + 0.01f, y1, 0, 1, 0, 1, 0, 1},
		{x1 + 0.01f, y0, 0, 1, 0, 1, 0, 1}, {x1 + 0.01f, y1, 0, 1, 0, 1, 0, 1}, {x0 + 0.01f, y1, 0, 1, 0, 1, 0, 1}};
	Draw(edge, 6);  // from 10.2, 6.25 to 13.2, 8.75
	fill({11, 7, 3, 2}, 0xFF00FF00);
	Compare(Pixels(color), want, W, "pixel centres");

	// the viewport's depths; a target freed is a target no more
	VkTargets_SetDepthStencil(depth);
	VkTargets_Clear(2, nullptr, 0, 0, 1.0f, 0, false);
	VkTargets_SetViewport(0, 0, W, H, 0.25f, 0.75f);
	Draw(all, 6, true);
	const std::vector<u8> bytes = DepthBytes(depth, VK_IMAGE_ASPECT_DEPTH_BIT, 2);
	u16 middle;
	memcpy(&middle, &bytes[(W * 3 + 3) * 2], 2);
	CHECK(abs(middle - 32768) <= 1, "0.5 in 0.25 to 0.75 is %u", middle);
	VkTexture_Release(depth);
	CHECK(!VkTargets_Clear(2, nullptr, 0, 0, 0.0f, 0, false), "a depth surface that is gone was cleared");
	CHECK(VkTargets_Clear(1, nullptr, 0, 0, 0.0f, 0, false), "the colour beside it");
	VkFrame_Submit();
	VkRecording();
	VkTexture_Release(color);
}

// ---- copies ------------------------------------------------------------------------------------------------
static std::vector<u32> Fill(VkTexture *texture)
{
	std::vector<u32> texels(texture->image.extent.width * texture->image.extent.height);
	for (u32 &texel : texels)
		texel = Random(0x1000000) | Random(256) << 24;
	VkTexture_Write(texture, 0, 0, 0, 0, 0, texture->image.extent.width, texture->image.extent.height, 1, texels.data(),
		texture->image.extent.width * 4, 0);
	return texels;
}

// One pixel of a StretchRect: the source under the destination pixel's centre.
static bool SameStretched(u32 got, const std::vector<u32> &from, int fw, int fh, const RECT &a, const RECT &b, int x, int y, bool linear)
{
	const double u = a.left + (x - b.left + 0.5) * (a.right - a.left) / (b.right - b.left);
	const double v = a.top + (y - b.top + 0.5) * (a.bottom - a.top) / (b.bottom - b.top);
	if (!linear)
	{
		// a centre that falls on the line between two texels may take either, in both APIs
		const int us[2] = {(int)floor(u), (int)ceil(u) - 1}, vs[2] = {(int)floor(v), (int)ceil(v) - 1};
		bool same = false;
		for (int k = 0; k < 4; k++)
			same |= got == from[vs[k >> 1] * fw + us[k & 1]];
		return same;
	}
	const int x0 = (int)floor(u - 0.5), y0 = (int)floor(v - 0.5);
	const double fx = u - 0.5 - x0, fy = v - 0.5 - y0;
	for (u32 shift = 0; shift < 32; shift += 8)
	{
		double sum = 0;
		for (int k = 0; k < 4; k++)
		{
			const int tx = x0 + (k & 1), ty = y0 + (k >> 1);
			const int cx = tx < 0 ? 0 : tx >= fw ? fw - 1 : tx, cy = ty < 0 ? 0 : ty >= fh ? fh - 1 : ty;
			sum += (k & 1 ? fx : 1 - fx) * (k >> 1 ? fy : 1 - fy) * (from[cy * fw + cx] >> shift & 255);
		}
		if (fabs(sum - (got >> shift & 255)) > 2.5)  // the filter's weights have 8 bits
			return false;
	}
	return true;
}

static void TestStretch()
{
	const u32 formats[] = {0x15, 0x16};
	for (u32 fromFormat : formats)
	{
		for (u32 toFormat : formats)
		{
			VkTexture *from = Texture(W, H, fromFormat, 1), *to = Texture(48, 30, toFormat, 1);
			std::vector<u32> source = Fill(from), want = Fill(to);
			if (fromFormat == 0x16 && toFormat == 0x15)
				for (u32 &texel : source)
					texel |= 0xFF000000;  // what the format doesn't have is 1
			const RECT rects[][2] = {{{4, 5, 14, 13}, {1, 2, 11, 10}}, {{4, 4, 12, 12}, {20, 1, 44, 13}}, {{0, 0, 40, 32}, {2, 14, 22, 30}},
				{{30, 20, 40, 32}, {38, 18, 48, 30}}};
			for (u32 filter = 0; filter < 3; filter++)
			{
				for (const auto &r : rects)
				{
					CHECK(VkTexture_StretchRect(from, &r[0], to, &r[1], filter), "stretch: %s", gfxVk.error);
					const std::vector<u32> got = Pixels(to);
					u32 wrong = 0;
					for (int y = 0; y < 30; y++)
					{
						for (int x = 0; x < 48; x++)
						{
							const u32 pixel = got[y * 48 + x];
							const bool inside = x >= r[1].left && x < r[1].right && y >= r[1].top && y < r[1].bottom;
							const bool same = inside ? SameStretched(pixel, source, W, H, r[0], r[1], x, y, filter == 2)
								: pixel == want[y * 48 + x];
							if (!same && !wrong++)
								CHECK(false, "%X to %X, filter %u: %d, %d (%s) is %08X", fromFormat, toFormat, filter, x, y,
									inside ? "copied" : "outside", pixel);
						}
					}
					want = got;
				}
			}
			// Direct3D 9 refuses these, and nothing changes
			const RECT outside = {40, 20, 49, 30}, negative = {-1, 0, 5, 5}, empty = {5, 5, 5, 9}, mirrored = {9, 9, 5, 5};
			for (const RECT &r : {outside, negative, empty, mirrored})
				CHECK(!VkTexture_StretchRect(from, nullptr, to, &r, 2) && !VkTexture_StretchRect(to, &r, from, nullptr, 0), "a bad rectangle");
			CHECK(!VkTexture_StretchRect(to, &rects[0][0], to, &rects[1][1], 0), "a surface onto itself");
			Compare(Pixels(to), want, 48, "after refused copies");
			VkTexture_Release(from);
			VkTexture_Release(to);
		}
	}

	// whole surfaces of the same kind, and other formats
	VkTexture *a = Texture(W, H, 0x72, 1), *b = Texture(W, H, 0x72, 1), *color = Texture(W, H, 0x15, 1);
	std::vector<float> numbers(W * H);
	for (float &number : numbers)
		number = (float)Random(100000) / 7 - 5000;
	VkTexture_Write(a, 0, 0, 0, 0, 0, W, H, 1, numbers.data(), W * 4, 0);
	CHECK(VkTexture_StretchRect(a, nullptr, b, nullptr, 2), "R32F");
	std::vector<u32> bits(W * H);
	memcpy(bits.data(), numbers.data(), W * H * 4);
	Compare(Pixels(b), bits, W, "R32F");
	const std::vector<u32> texels = Fill(color);
	CHECK(VkTexture_StretchRect(color, nullptr, b, nullptr, 0), "A8R8G8B8 to R32F");
	const std::vector<u32> converted = Pixels(b);
	for (int i = 0; i < W * H; i++)
	{
		float red;
		memcpy(&red, &converted[i], 4);
		if (fabsf(red - (texels[i] >> 16 & 255) / 255.0f) > 1e-6f)
		{
			CHECK(false, "red %u became %f", texels[i] >> 16 & 255, red);
			break;
		}
	}
	// the copies are ordered with the draws around them, and drawing goes on where it was
	VkTargets_SetColor(0, color, W, H);
	VkTexture *early = Texture(W, H, 0x15, 1), *late = Texture(20, 16, 0x15, 1);
	DrawRect(W, H, 0, 0, W, H, 0, 0xFF112233);
	VkTexture_StretchRect(color, nullptr, early, nullptr, 0);
	DrawRect(W, H, 0, 0, 20, H, 0, 0xFF445566);
	VkTexture_StretchRect(color, nullptr, late, nullptr, 0);
	DrawRect(W, H, 30, 0, W, H, 0, 0xFF778899);
	std::vector<u32> first(W * H, 0xFF112233), half(20 * 16), last(W * H);
	for (int i = 0; i < 20 * 16; i++)
		half[i] = i % 20 < 10 ? 0xFF445566 : 0xFF112233;
	for (int i = 0; i < W * H; i++)
		last[i] = i % W < 20 ? 0xFF445566 : i % W < 30 ? 0xFF112233 : 0xFF778899;
	Compare(Pixels(early), first, W, "a copy between draws");
	Compare(Pixels(late), half, 20, "a second one");
	Compare(Pixels(color), last, W, "the draws around them");

	// rows further apart than they are long; read back in the middle of a frame, which goes on
	std::vector<u32> spaced((W + 3) * H, 0xABABABAB);
	const u64 frame = gfxVk.frameNumber;
	CHECK(VkTexture_ReadBack(color, spaced.data(), (W + 3) * 4), "%s", gfxVk.error);
	CHECK(gfxVk.frameNumber == frame, "a read back ended the frame");
	for (int i = 0; i < (W + 3) * H; i++)
		if (spaced[i] != (i % (W + 3) < W ? last[i / (W + 3) * W + i % (W + 3)] : 0xABABABAB))
		{
			CHECK(false, "spaced rows: %d is %08X", i, spaced[i]);
			break;
		}
	DrawRect(W, H, 0, 0, 5, 5, 0, 0xFFFFFFFF);
	CHECK(Pixels(color)[4 * W + 4] == 0xFFFFFFFF && Pixels(color)[5 * W + 5] == 0xFF445566, "drawing after a read back");
	for (VkTexture *texture : {a, b, color, early, late})
		VkTexture_Release(texture);
}

static void TestSamples()
{
	VkTexture *many = Texture(W, H, 0x15, 1, 4), *one = Texture(W, H, 0x15, 1), *small = Texture(8, H, 0x15, 1);
	VkTexture *alsoMany = Texture(W, H, 0x15, 1, 4);
	VkTexture *depthMany = Texture(W, H, 0x4B, 2, 4), *depthOne = Texture(W, H, 0x4B, 2), *depthCopy = Texture(W, H, 0x4B, 2);
	CHECK(!VkTexture_ReadBack(many, nullptr, 0), "several samples can't be read back");
	VkTargets_SetColor(0, many, W, H);
	VkTargets_SetDepthStencil(depthMany);
	VkTargets_Clear(7, nullptr, 0, 0xFF000000, 1.0f, 0x21, false);
	// a triangle in all samples of the pixels to the left; its slope gives each pixel its own depth
	const Vertex v[3] = {{-1, 1, 0, 1, 0, 0.6f, 1, 1}, {1, 1, 1, 1, 0, 0.6f, 1, 1}, {-1, -1, 0, 1, 0, 0.6f, 1, 1}};
	Draw(v, 3, true);
	const RECT quarter = {4, 4, 24, 20}, place = {1, 2, 21, 18};
	VkTargets_Clear(4, &quarter, 1, 0, 0, 0x84, false);
	CHECK(VkTexture_StretchRect(many, nullptr, one, nullptr, 2), "resolve: %s", gfxVk.error);
	const std::vector<u32> resolved = Pixels(one);
	CHECK(resolved[3 * W + 3] == 0xFF0099FF && resolved[W * H - 1] == 0xFF000000, "resolved %08X, %08X", resolved[3 * W + 3],
		resolved[W * H - 1]);
	u32 partial = 0;
	for (u32 pixel : resolved)
		partial += pixel != 0xFF0099FF && pixel != 0xFF000000;
	CHECK(partial > 10, "%u pixels between the two", partial);
	// a part, unscaled and scaled; to several samples again
	VkTargets_SetColor(0, one, W, H);
	VkTargets_SetDepthStencil(nullptr);
	std::vector<u32> want(W * H, 0x01020304);
	VkTargets_Clear(1, nullptr, 0, 0x01020304, 0, 0, false);
	CHECK(VkTexture_StretchRect(many, &quarter, one, &place, 0), "a part resolved");
	for (int y = 2; y < 18; y++)
		for (int x = 1; x < 21; x++)
			want[y * W + x] = resolved[(y + 2) * W + x + 3];
	Compare(Pixels(one), want, W, "a part resolved");
	CHECK(VkTexture_StretchRect(many, nullptr, small, nullptr, 0), "resolved and scaled");
	std::vector<u32> scaled(8 * H);
	for (int i = 0; i < 8 * H; i++)
		scaled[i] = resolved[i / 8 * W + i % 8 * 5 + 2];
	Compare(Pixels(small), scaled, 8, "resolved and scaled");
	CHECK(VkTexture_StretchRect(small, nullptr, alsoMany, nullptr, 0), "to several samples: %s", gfxVk.error);
	CHECK(VkTexture_StretchRect(alsoMany, nullptr, one, nullptr, 0), "and back");
	for (int i = 0; i < W * H; i++)
		want[i] = scaled[i / W * 8 + i % W / 5];
	Compare(Pixels(one), want, W, "to several samples and back");
	CHECK(VkTexture_StretchRect(many, nullptr, alsoMany, nullptr, 0) && VkTexture_StretchRect(alsoMany, nullptr, one, nullptr, 0),
		"several samples as they are");
	Compare(Pixels(one), resolved, W, "several samples as they are");

	// several samples without alpha, of the size and Vulkan format just resolved with it
	VkTexture *opaque = Texture(W, H, 0x16, 1, 4);
	VkTargets_SetColor(0, opaque, W, H);
	VkTargets_Clear(1, nullptr, 0, 0x40102030, 0, 0, false);
	CHECK(VkTexture_StretchRect(many, nullptr, small, nullptr, 0) && VkTexture_StretchRect(opaque, nullptr, one, nullptr, 0), "resolves");
	Compare(Pixels(one), std::vector<u32>(W * H, 0xFF102030), W, "resolved without alpha");
	VkTexture_Release(opaque);

	// depth: the first sample's, which lies 1/8 left of the pixel's centre
	CHECK(VkTexture_StretchRect(depthMany, nullptr, depthOne, nullptr, 0), "depth resolve: %s", gfxVk.error);
	CHECK(VkTexture_StretchRect(depthOne, nullptr, depthCopy, nullptr, 0), "depth copy: %s", gfxVk.error);
	CHECK(!VkTexture_StretchRect(depthOne, &quarter, depthCopy, &place, 0), "a part of a depth surface");
	CHECK(!VkTexture_StretchRect(depthOne, nullptr, one, nullptr, 0), "depth to colour");
	const std::vector<u8> bytes = DepthBytes(depthCopy, VK_IMAGE_ASPECT_DEPTH_BIT, 4);
	const bool d24 = depthCopy->image.format == VK_FORMAT_D24_UNORM_S8_UINT;
	u32 wrong = 0;
	for (int y = 0; y < H; y++)
	{
		for (int x = 0; x < W; x++)
		{
			u32 raw;
			memcpy(&raw, &bytes[(y * W + x) * 4], 4);
			float depth;
			memcpy(&depth, &raw, 4);
			if (d24)
				depth = (raw & 0xFFFFFF) / 16777215.0f;
			// sample 0 at 0.375, 0.125 of the pixel, and Direct3D's half pixel
			const float sx = (x + 0.375f - 0.5f) / W, sy = (y + 0.125f - 0.5f) / H;
			const bool inside = sx + sy < 1 && sx >= 0 && sy >= 0;
			if (fabsf(sx + sy - 1) < 1e-3f)
				continue;
			if (fabsf(depth - (inside ? sx : 1.0f)) > 1e-4f && !wrong++)
				CHECK(false, "resolved depth %d, %d is %f, not %f", x, y, depth, inside ? sx : 1.0f);
		}
	}
	std::vector<u8> stencil(W * H, 0x21);
	for (int y = 4; y < 20; y++)
		for (int x = 4; x < 24; x++)
			stencil[y * W + x] = 0x84;
	Compare(DepthBytes(depthCopy, VK_IMAGE_ASPECT_STENCIL_BIT, 1), stencil, W, "resolved stencil");
	for (VkTexture *texture : {many, one, small, alsoMany, depthMany, depthOne, depthCopy})
		VkTexture_Release(texture);
}

// ---- the engine's functions --------------------------------------------------------------------------------
static void TestEngine()
{
	VkTexture *frame = Texture(W, H, 0x15, 1), *depth = Texture(W, H, 0x50, 2), *shadow = Texture(16, 16, 0x50, 2);
	gfxRenderTargets[1] = {nullptr, (IDirect3DSurface9 *)frame, (IDirect3DSurface9 *)depth, W, H};
	gfxRenderTargets[2] = {nullptr, nullptr, (IDirect3DSurface9 *)shadow, 16, 16};
	static GfxCmdBufState state;
	static GfxCmdBufSourceState source;
	const GfxCmdBufContext context = {&source, &state};
	state.renderTargetId = 16;
	Vk_R_SetRenderTarget(context, 1);
	VkTargets_Clear(3, nullptr, 0, 0xFF000000, 1.0f, 0, false);
	std::vector<u32> want(W * H, 0xFF000000);
	const auto fill = [&](Rect r, u32 value) {
		for (int y = 0; y < H; y++)
			for (int x = 0; x < W; x++)
				if (In(r, x, y))
					want[y * W + x] = value;
	};
	const auto draw = [&](u32 argb, float z) {
		const float r = (argb >> 16 & 255) / 255.0f, g = (argb >> 8 & 255) / 255.0f, b = (argb & 255) / 255.0f;
		const Vertex all[6] = {{-1, 1, z, 1, r, g, b, 1}, {1, 1, z, 1, r, g, b, 1}, {-1, -1, z, 1, r, g, b, 1},
			{1, 1, z, 1, r, g, b, 1}, {1, -1, z, 1, r, g, b, 1}, {-1, -1, z, 1, r, g, b, 1}};
		Draw(all, 6, true);
	};
	Vk_R_HW_DisableScissor(&state);
	const GfxViewport view = {2, 3, 30, 20}, scissor = {10, 0, 9, 9}, scene = {0, 0, 24, 24};
	Vk_R_SetViewport(&state, &view);
	VkFrame_Submit();
	Vk_R_SetViewport(&state, &view);  // the same: nothing to do, and it holds in the new frame
	draw(0xFFFF0000, 0.5f);
	fill({2, 3, 30, 20}, 0xFFFF0000);
	Compare(Pixels(frame), want, W, "R_SetViewport");
	Vk_R_HW_EnableScissor2D(&state, &scissor);
	draw(0xFF00FF00, 0.25f);
	fill({10, 3, 9, 6}, 0xFF00FF00);
	Compare(Pixels(frame), want, W, "R_HW_EnableScissor2D");
	// the view model (0 to 1/64) lies before everything of the scene (1/64 to 1)
	Vk_R_HW_DisableScissor(&state);
	Vk_R_ChangeDepthRange(&state, 1);
	draw(0xFF0000FF, 1.0f);
	fill({2, 3, 30, 20}, 0xFF0000FF);
	Vk_R_ChangeDepthRange(&state, 0);
	draw(0xFFFFFFFF, 0.001f);
	Compare(Pixels(frame), want, W, "R_ChangeDepthRange");
	source.sceneViewport = scene;
	source.viewportIsDirty = true;
	const GfxViewport tall = {20, 0, 10, 40};
	Vk_R_ChangeDepthRange(&state, 1);
	Vk_R_HW_EnableScissor(context, &tall);
	draw(0xFFABCDEF, 0.0f);
	fill({20, 0, 4, 24}, 0xFFABCDEF);
	Compare(Pixels(frame), want, W, "R_HW_EnableScissor");
	CHECK(s_set3d == 1 && !source.viewportIsDirty, "R_HW_EnableScissor didn't bring the view up to date");
	// a target of depth alone, and back
	Vk_R_HW_DisableScissor(&state);
	Vk_R_SetRenderTarget(context, 2);
	CHECK(state.viewport.width == 16 && state.depthRangeType == -1 && source.viewportIsDirty, "the state of a new target");
	VkTargets_Clear(2, nullptr, 0, 0, 1.0f, 0, false);
	const RECT corner = {8, 8, 40, 40};
	VkTargets_Clear(2, &corner, 1, 0, 0.0f, 0, false);
	const std::vector<u8> bytes = DepthBytes(shadow, VK_IMAGE_ASPECT_DEPTH_BIT, 2);
	CHECK(bytes[0] == 255 && bytes[(16 * 15 + 15) * 2] == 0, "a target of depth alone");
	Vk_R_SetRenderTarget(context, 1);
	Compare(Pixels(frame), want, W, "the target before it");
	for (VkTexture *texture : {frame, depth, shadow})
		VkTexture_Release(texture);
}

int main()
{
	if (!StartVulkan())
		return 1;
	MakeDrawing();
	TestClears();
	TestState();
	TestStretch();
	TestSamples();
	TestEngine();
	CHECK(s_flushes == 0, "resources flushed with nothing waiting");
	vkResourcesWaiting = 1;
	VkRecording();
	CHECK(s_flushes == 1 && !vkResourcesWaiting, "waiting resources weren't flushed");
	VkRenderer_WaitIdle();
	CHECK(s_texturesAlive == 0, "%d textures left", s_texturesAlive);
	FreeDrawing();
	GfxVkCopy_Shutdown();
	GfxVkPipelines_Shutdown();
	return Finish("targets");
}
