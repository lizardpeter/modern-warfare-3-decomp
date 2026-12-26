// enhanced/gfx_d3d/r_light_grid.cpp: the light on models, faster (P0057; B0069).
//
// A model's light is 56 colours, one for each direction, mixed from the corners of the light grid around it, with the
// map's lights that are for characters only added, and written to a 4 x 4 x 4 box of a volume texture. The Store does
// it a byte at a time. Here the same whole-number arithmetic is done 16 colour channels at a time with AVX2,
// and the added lights, whose sums are the original's in its order, eight directions at a time.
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

// Accumulate weighted colours with 16-bit wraparound.
AVX2 static void R_AddCornersAVX2(const GfxLightGridColors *colors, const unsigned short *corner, const unsigned short *weight,
                                  unsigned int corners, unsigned short *channels)
{
	enum { WHOLE = GRID_CHANNELS / 16 };
	__m256i sum[WHOLE] = {};
	__m128i last = _mm_setzero_si128();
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
AVX2 static void R_PackChannels(const unsigned short *channels, unsigned char *out)
{
	static_assert(GRID_CHANNELS == 5 * 32 + 8);
	const __m256i half = _mm256_set1_epi16(0x7F);
#pragma clang loop unroll(full)
	for (int c = 0; c < 160; c += 32)
	{
		const __m256i *p = (const __m256i *)(channels + c);
		__m256i a = _mm256_srli_epi16(_mm256_add_epi16(_mm256_load_si256(p), half), 8);
		__m256i b = _mm256_srli_epi16(_mm256_add_epi16(_mm256_load_si256(p + 1), half), 8);
		// Packing works within each 128-bit lane. Restore contiguous RGB order.
		_mm256_storeu_si256((__m256i *)(out + c), _mm256_permute4x64_epi64(_mm256_packus_epi16(a, b), 0xD8));
	}
	__m128i tail = _mm_load_si128((const __m128i *)(channels + 160));
	tail = _mm_srli_epi16(_mm_add_epi16(tail, _mm_set1_epi16(0x7F)), 8);
	_mm_storel_epi64((__m128i *)(out + 160), _mm_packus_epi16(tail, tail));
}

// Store 1401B3210  gfx_d3d/rb_light.cpp (R_FixedPointBlendLightGridColors)
AVX2 void R_FixedPointBlendLightGridColors(const GfxLightGrid *grid, const unsigned short *colorsIndex, const unsigned short *weight,
                                      unsigned int colorsCount, GfxLightGridColors *out, const float *origin, const float *a,
                                      const float *b)
{
	alignas(32) unsigned short channels[GRID_CHANNELS];
	if (colorsCount < 2)  // the original adds the second without a look at the count
		colorsCount = 2;
	R_AddCornersAVX2(grid->colors, colorsIndex, weight, colorsCount, channels);
	if (origin || a || b)
	{
		R_AddHeroOnlyLightsToGridColors(channels, origin, a, b);
		if (data_14442ECE8->current.enabled && data_14442ECF0->current.enabled && data_14442ED08->current.enabled)
			R_ApplyLightGridTweaksToLightGridColors(channels);
	}
	R_PackChannels(channels, out->rgb[0]);
}

// Store 1401B2A70  gfx_d3d/rb_light.cpp (R_SetLightGridColorsFromIndex's colours: one corner's, with the lights added)
AVX2 void sub_1401B2A70(const GfxLightGrid *grid, int colorsIndex, GfxLightGridColors *out, const GfxLightGridColors **colors,
                   const float *origin, const float *a, const float *b)
{
	if (!data_14442ED08->current.enabled && !b)
		return;
	alignas(32) unsigned short channels[GRID_CHANNELS];
	const unsigned short corner = 0, weight = 0x100;
	R_AddCornersAVX2(*colors, &corner, &weight, 1, channels);
	if (colorsIndex != grid->colorCount - 1)
		R_AddHeroOnlyLightsToGridColors(channels, origin, a, b);
	if (data_14442ECE8->current.enabled && data_14442ECF0->current.enabled)
		R_ApplyLightGridTweaksToLightGridColors(channels);
	R_PackChannels(channels, out->rgb[0]);
	*colors = out;
}

// Each interior row has two consecutive outside texels and repeats the first
// and last colours of a boundary row in the middle. The other rows are contiguous.
static constexpr unsigned char s_rowStart[16] = {0, 4, 8, 12, 16, 20, 22, 24, 28, 32, 34, 36, 40, 44, 48, 52};
static constexpr signed char s_repeatRow[16] = {-1, -1, -1, -1, -1, 0, 12, -1, -1, 40, 52, -1, -1, -1, -1, -1};

AVX2 static inline __m128i R_LoadRGBRow(const unsigned char *bytes, int first)
{
	// The final row ends at the last byte of the grid.
	if (first == 52)
		return _mm_srli_si128(_mm_loadu_si128((const __m128i *)(bytes + GRID_CHANNELS - 16)), 4);
	return _mm_loadu_si128((const __m128i *)(bytes + first * 3));
}

// Store 1401B4C00  gfx_d3d/rb_light.cpp (R_SetLightGridColors)
AVX2 void R_SetLightGridColors(const GfxLightGridColors *colors, unsigned char primaryLightWeight, unsigned char *texels)
{
	const __m128i order = _mm_setr_epi8(2, 1, 0, -1, 5, 4, 3, -1, 8, 7, 6, -1, 11, 10, 9, -1);
	const __m128i outside = _mm_setr_epi8(2, 1, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, 5, 4, 3, -1);
	const __m128i inside = _mm_setr_epi8(-1, -1, -1, -1, 2, 1, 0, -1, 11, 10, 9, -1, -1, -1, -1, -1);
	const __m128i alphas = _mm_set1_epi32((int)((unsigned int)primaryLightWeight << 24));
	const unsigned char *bytes = (const unsigned char *)colors;
	const int nextRow = data_1441904C8, nextSlice = data_1441904CC;
#pragma clang loop unroll(full)
	for (int row = 0; row < 16; ++row)
	{
		__m128i source = R_LoadRGBRow(bytes, s_rowStart[row]);
		__m128i four;
		if (s_repeatRow[row] < 0)
			four = _mm_shuffle_epi8(source, order);
		else
		{
			__m128i corners = R_LoadRGBRow(bytes, s_repeatRow[row]);
			four = _mm_or_si128(_mm_shuffle_epi8(source, outside), _mm_shuffle_epi8(corners, inside));
		}
		_mm_storeu_si128((__m128i *)texels, _mm_or_si128(four, alphas));
		texels += (row & 3) == 3 ? nextSlice : nextRow;
	}
}

// Store 1401F0990  gfx_d3d/r_pointlights.cpp (GatherIncidentEnergyInSpaceForLightFromDir)
// Adds a light to the directions it comes from.
AVX2 void GatherIncidentEnergyInSpaceForLightFromDir(const float *color, const float *dir, float (*energy)[3])
{
	const __m256 x = _mm256_set1_ps(dir[0]), y = _mm256_set1_ps(dir[1]), z = _mm256_set1_ps(dir[2]);
	const float r = color[0], g = color[1], b = color[2];
	const __m256 light[] = {_mm256_setr_ps(r,g,b,r,g,b,r,g), _mm256_setr_ps(b,r,g,b,r,g,b,r), _mm256_setr_ps(g,b,r,g,b,r,g,b)};
	const __m256i index[] = {_mm256_setr_epi32(0,0,0,1,1,1,2,2), _mm256_setr_epi32(2,3,3,3,4,4,4,5),
	                         _mm256_setr_epi32(5,5,6,6,6,7,7,7)};
	for (int i = 0; i < 56; i += 8)
	{
		// Each half holds four interleaved xyz triples across a, b and c.
		const float *d = data_144440760[i];
		__m256 a = _mm256_loadu2_m128(d + 12, d);
		__m256 mid = _mm256_loadu2_m128(d + 16, d + 4);
		__m256 c = _mm256_loadu2_m128(d + 20, d + 8);
		__m256 bc = _mm256_shuffle_ps(mid, c, _MM_SHUFFLE(2, 1, 3, 2));
		__m256 ab = _mm256_shuffle_ps(a, mid, _MM_SHUFFLE(1, 0, 2, 1));
		__m256 dx = _mm256_shuffle_ps(a, bc, _MM_SHUFFLE(2, 0, 3, 0));
		__m256 dy = _mm256_shuffle_ps(ab, bc, _MM_SHUFFLE(3, 1, 2, 0));
		__m256 dz = _mm256_shuffle_ps(ab, c, _MM_SHUFFLE(3, 0, 3, 1));
		__m256 dot = _mm256_add_ps(_mm256_add_ps(_mm256_mul_ps(dx, x), _mm256_mul_ps(dy, y)), _mm256_mul_ps(dz, z));
		if (!_mm256_movemask_ps(_mm256_cmp_ps(dot, _mm256_setzero_ps(), _CMP_GT_OQ)))
			continue;
		float *out = energy[i];
#pragma clang loop unroll(full)
		for (int j = 0; j < 3; ++j, out += 8)
		{
			__m256 scale = _mm256_permutevar8x32_ps(dot, index[j]);
			__m256 was = _mm256_loadu_ps(out);
			__m256 sum = _mm256_add_ps(_mm256_mul_ps(scale, light[j]), was);
			_mm256_storeu_ps(out, _mm256_blendv_ps(was, sum, _mm256_cmp_ps(scale, _mm256_setzero_ps(), _CMP_GT_OQ)));
		}
	}
}
