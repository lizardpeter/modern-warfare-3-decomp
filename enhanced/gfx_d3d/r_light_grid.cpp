// enhanced/gfx_d3d/r_light_grid.cpp: the light on models, faster (P0052; B0060).
//
// A model's light is 56 colours, one for each direction, mixed from the corners of the light grid around it, with the
// map's lights that are for characters only added, and written to a 4 x 4 x 4 box of a volume texture. The Store does
// it a byte at a time. Here the same whole-number arithmetic is done 16 colour channels at a time with AVX2 (8 with
// SSE2), and the added lights, whose sums are the original's in its order, four directions at a time.
#include "enhanced/cpu.h"
#include "qcommon/dvar.h"

enum { GRID_CHANNELS = 56 * 3 };

struct GfxLightGridColors
{
	unsigned char rgb[56][3];
};
static_assert(sizeof(GfxLightGridColors) == GRID_CHANNELS, "GfxLightGridColors");

struct GfxLightGrid  // as far as it is read here
{
	char unknown0[0x48];
	int colorCount;
	int unknown4C;
	const GfxLightGridColors *colors;
};

extern dvar_t *data_14442ED08;  // the characters' own lights
extern dvar_t *data_14442ECE8;  // the light grid tweaks, both on
extern dvar_t *data_14442ECF0;
extern float data_144440760[56][3];  // the 56 directions
extern int data_1441904C8;  // the texture lock's row pitch
extern int data_1441904CC;  // from a slice's last row to the next slice's first

void R_ApplyLightGridTweaksToLightGridColors(unsigned short *channels);
void R_AddHeroOnlyLightsToGridColors(unsigned short *channels, const float *origin, const float *a, const float *b);

#define AVX2 __attribute__((target("avx2")))

static int s_hasAVX2 = -1;  // set to the same value by whichever worker is first

static inline bool R_LightHasAVX2()
{
	if (s_hasAVX2 < 0)
		s_hasAVX2 = Enhanced_CpuHasAVX2();
	return s_hasAVX2 != 0;
}

// Adds the colours of each corner times its weight; 16 bits, wrapping as the original's
static void R_AddCornersSSE2(const GfxLightGridColors *colors, const unsigned short *corner, const unsigned short *weight,
                             unsigned int corners, unsigned short *channels)
{
	__m128i zero = _mm_setzero_si128();
	for (; corners; --corners, ++corner, ++weight)
	{
		const unsigned char *in = colors[*corner].rgb[0];
		__m128i w = _mm_set1_epi16((short)*weight);
#pragma clang loop unroll(full)
		for (int c = 0; c < GRID_CHANNELS; c += 8)
		{
			__m128i *sum = (__m128i *)(channels + c);
			__m128i bytes = _mm_unpacklo_epi8(_mm_loadl_epi64((const __m128i *)(in + c)), zero);
			_mm_store_si128(sum, _mm_add_epi16(_mm_load_si128(sum), _mm_mullo_epi16(bytes, w)));
		}
	}
}

AVX2 static void R_AddCornersAVX2(const GfxLightGridColors *colors, const unsigned short *corner, const unsigned short *weight,
                                  unsigned int corners, unsigned short *channels)
{
	enum { WHOLE = GRID_CHANNELS / 16 };
	__m256i sum[WHOLE];
	__m128i last = _mm_load_si128((const __m128i *)(channels + WHOLE * 16));
#pragma clang loop unroll(full)
	for (int i = 0; i < WHOLE; ++i)
		sum[i] = _mm256_load_si256((const __m256i *)(channels + i * 16));
	for (; corners; --corners, ++corner, ++weight)
	{
		const unsigned char *in = colors[*corner].rgb[0];
		__m256i w = _mm256_set1_epi16((short)*weight);
#pragma clang loop unroll(full)
		for (int i = 0; i < WHOLE; ++i)
			sum[i] = _mm256_add_epi16(
			    sum[i], _mm256_mullo_epi16(_mm256_cvtepu8_epi16(_mm_loadu_si128((const __m128i *)(in + i * 16))), w));
		last = _mm_add_epi16(last, _mm_mullo_epi16(_mm_cvtepu8_epi16(_mm_loadl_epi64((const __m128i *)(in + WHOLE * 16))),
		                                           _mm256_castsi256_si128(w)));
	}
#pragma clang loop unroll(full)
	for (int i = 0; i < WHOLE; ++i)
		_mm256_store_si256((__m256i *)(channels + i * 16), sum[i]);
	_mm_store_si128((__m128i *)(channels + WHOLE * 16), last);
}

// Back to bytes: (channel + 0x7F) >> 8, its low byte
static void R_PackChannels(const unsigned short *channels, unsigned char *out)
{
	__m128i half = _mm_set1_epi16(0x7F);
#pragma clang loop unroll(full)
	for (int c = 0; c < GRID_CHANNELS; c += 8)
	{
		__m128i w = _mm_srli_epi16(_mm_add_epi16(_mm_loadu_si128((const __m128i *)(channels + c)), half), 8);
		_mm_storel_epi64((__m128i *)(out + c), _mm_packus_epi16(w, w));
	}
}

// Store 1401B3210  gfx_d3d/rb_light.cpp (R_FixedPointBlendLightGridColors)
void R_FixedPointBlendLightGridColors(const GfxLightGrid *grid, const unsigned short *colorsIndex, const unsigned short *weight,
                                      unsigned int colorsCount, GfxLightGridColors *out, const float *origin, const float *a,
                                      const float *b)
{
	alignas(32) unsigned short channels[GRID_CHANNELS] = {};
	if (colorsCount < 2)  // the original adds the second without a look at the count
		colorsCount = 2;
	if (R_LightHasAVX2())
		R_AddCornersAVX2(grid->colors, colorsIndex, weight, colorsCount, channels);
	else
		R_AddCornersSSE2(grid->colors, colorsIndex, weight, colorsCount, channels);
	if (origin || a || b)
	{
		R_AddHeroOnlyLightsToGridColors(channels, origin, a, b);
		if (data_14442ECE8->current.enabled && data_14442ECF0->current.enabled && data_14442ED08->current.enabled)
			R_ApplyLightGridTweaksToLightGridColors(channels);
	}
	R_PackChannels(channels, out->rgb[0]);
}

// Store 1401B2A70  gfx_d3d/rb_light.cpp (R_SetLightGridColorsFromIndex's colours: one corner's, with the lights added)
void sub_1401B2A70(const GfxLightGrid *grid, int colorsIndex, GfxLightGridColors *out, const GfxLightGridColors **colors,
                   const float *origin, const float *a, const float *b)
{
	if (!data_14442ED08->current.enabled && !b)
		return;
	alignas(32) unsigned short channels[GRID_CHANNELS] = {};
	const unsigned short corner = 0, weight = 0x100;
	R_AddCornersSSE2(*colors, &corner, &weight, 1, channels);
	if (colorsIndex != grid->colorCount - 1)
		R_AddHeroOnlyLightsToGridColors(channels, origin, a, b);
	if (data_14442ECE8->current.enabled && data_14442ECF0->current.enabled)
		R_ApplyLightGridTweaksToLightGridColors(channels);
	R_PackChannels(channels, out->rgb[0]);
	*colors = out;
}

// The colour of each texel of the box, row by row: the outside of the box is the 56 directions, and the 8 texels inside
// repeat a corner's
static constexpr unsigned char s_texelColor[16][4] = {
    {0, 1, 2, 3},     {4, 5, 6, 7},     {8, 9, 10, 11},   {12, 13, 14, 15}, {16, 17, 18, 19}, {20, 0, 3, 21},
    {22, 12, 15, 23}, {24, 25, 26, 27}, {28, 29, 30, 31}, {32, 40, 43, 33}, {34, 52, 55, 35}, {36, 37, 38, 39},
    {40, 41, 42, 43}, {44, 45, 46, 47}, {48, 49, 50, 51}, {52, 53, 54, 55}};

static inline unsigned int R_Texel(const unsigned char *rgb, unsigned int alpha)
{
	return alpha | rgb[0] << 16 | rgb[1] << 8 | rgb[2];
}

AVX2 static void R_WriteTexelsAVX2(const GfxLightGridColors *colors, unsigned int alpha, unsigned char *texels)
{
	const __m128i order = _mm_setr_epi8(2, 1, 0, -1, 5, 4, 3, -1, 8, 7, 6, -1, 11, 10, 9, -1);
	const __m128i alphas = _mm_set1_epi32((int)alpha);
	const int nextRow = data_1441904C8, nextSlice = data_1441904CC;
#pragma clang loop unroll(full)
	for (int row = 0; row < 16; ++row)
	{
		const unsigned char *c = s_texelColor[row];
		__m128i four;
		if (c[3] == c[0] + 3)
			// the last row's 16 bytes would end past the colours: it is read from 4 bytes before them
			four = c[0] < 52 ? _mm_loadu_si128((const __m128i *)colors->rgb[c[0]])
			                 : _mm_srli_si128(_mm_loadu_si128((const __m128i *)(colors->rgb[52] - 4)), 4);
		else
		{
			alignas(16) unsigned int t[4];
			for (int i = 0; i < 4; ++i)
				t[i] = R_Texel(colors->rgb[c[i]], alpha);
			_mm_storeu_si128((__m128i *)texels, _mm_load_si128((const __m128i *)t));
			texels += nextRow;
			continue;
		}
		_mm_storeu_si128((__m128i *)texels, _mm_or_si128(_mm_shuffle_epi8(four, order), alphas));
		texels += (row & 3) == 3 ? nextSlice : nextRow;
	}
}

static void R_WriteTexels(const GfxLightGridColors *colors, unsigned int alpha, unsigned char *texels)
{
	const int nextRow = data_1441904C8, nextSlice = data_1441904CC;
#pragma clang loop unroll(full)
	for (int row = 0; row < 16; ++row)
	{
#pragma clang loop unroll(full)
		for (int i = 0; i < 4; ++i)
			((unsigned int *)texels)[i] = R_Texel(colors->rgb[s_texelColor[row][i]], alpha);
		texels += (row & 3) == 3 ? nextSlice : nextRow;
	}
}

// Store 1401B4C00  gfx_d3d/rb_light.cpp (R_SetLightGridColors)
void R_SetLightGridColors(const GfxLightGridColors *colors, unsigned char primaryLightWeight, unsigned char *texels)
{
	if (R_LightHasAVX2())
		R_WriteTexelsAVX2(colors, (unsigned int)primaryLightWeight << 24, texels);
	else
		R_WriteTexels(colors, (unsigned int)primaryLightWeight << 24, texels);
}

// Store 1401F0990  gfx_d3d/r_pointlights.cpp (GatherIncidentEnergyInSpaceForLightFromDir)
// Adds a light to the directions it comes from.
void GatherIncidentEnergyInSpaceForLightFromDir(const float *color, const float *dir, float (*energy)[3])
{
	__m128 x = _mm_set1_ps(dir[0]), y = _mm_set1_ps(dir[1]), z = _mm_set1_ps(dir[2]);
	__m128 rgbr = _mm_setr_ps(color[0], color[1], color[2], color[0]);
	__m128 gbrg = _mm_shuffle_ps(rgbr, rgbr, _MM_SHUFFLE(1, 0, 2, 1)), brgb = _mm_shuffle_ps(rgbr, rgbr, _MM_SHUFFLE(2, 1, 0, 2));
	for (int i = 0; i < 56; i += 4)
	{
		const float *d = data_144440760[i];
		__m128 a = _mm_loadu_ps(d), b = _mm_loadu_ps(d + 4), c = _mm_loadu_ps(d + 8);  // xyzx yzxy zxyz
		__m128 bc = _mm_shuffle_ps(b, c, _MM_SHUFFLE(2, 1, 3, 2)), ab = _mm_shuffle_ps(a, b, _MM_SHUFFLE(1, 0, 2, 1));
		__m128 dx = _mm_shuffle_ps(a, bc, _MM_SHUFFLE(2, 0, 3, 0));
		__m128 dy = _mm_shuffle_ps(ab, bc, _MM_SHUFFLE(3, 1, 2, 0));
		__m128 dz = _mm_shuffle_ps(ab, c, _MM_SHUFFLE(3, 0, 3, 1));
		__m128 dot = _mm_add_ps(_mm_add_ps(_mm_mul_ps(dx, x), _mm_mul_ps(dy, y)), _mm_mul_ps(dz, z));
		__m128 lit = _mm_cmpgt_ps(dot, _mm_setzero_ps());
		if (!_mm_movemask_ps(lit))
			continue;
		float *out = energy[i];
		const __m128 light[3] = {rgbr, gbrg, brgb};
		const __m128 dots[3] = {_mm_shuffle_ps(dot, dot, _MM_SHUFFLE(1, 0, 0, 0)), _mm_shuffle_ps(dot, dot, _MM_SHUFFLE(2, 2, 1, 1)),
		                        _mm_shuffle_ps(dot, dot, _MM_SHUFFLE(3, 3, 3, 2))};
		const __m128 lits[3] = {_mm_shuffle_ps(lit, lit, _MM_SHUFFLE(1, 0, 0, 0)), _mm_shuffle_ps(lit, lit, _MM_SHUFFLE(2, 2, 1, 1)),
		                        _mm_shuffle_ps(lit, lit, _MM_SHUFFLE(3, 3, 3, 2))};
		for (int j = 0; j < 3; ++j, out += 4)
		{
			__m128 was = _mm_loadu_ps(out), sum = _mm_add_ps(_mm_mul_ps(dots[j], light[j]), was);
			_mm_storeu_ps(out, _mm_or_ps(_mm_and_ps(lits[j], sum), _mm_andnot_ps(lits[j], was)));
		}
	}
}
