// The CPU side of texture staging and capture. Both operate on unaligned byte buffers.
#pragma once

#include "enhanced/cpu.h"

namespace VkPixels
{
template <bool ALPHA>
__attribute__((target("avx2"))) static inline void ExpandRow(const unsigned char *src, unsigned char *dst, unsigned int width)
{
	// Duplicate the source into both lanes. One shuffle per eight output pixels.
	const __m256i order = ALPHA
	    ? _mm256_setr_epi8(0, 0, 0, 1, 2, 2, 2, 3, 4, 4, 4, 5, 6, 6, 6, 7, 8, 8, 8, 9, 10, 10, 10, 11, 12, 12, 12, 13, 14, 14, 14, 15)
	    : _mm256_setr_epi8(0, 0, 0, -1, 1, 1, 1, -1, 2, 2, 2, -1, 3, 3, 3, -1, 4, 4, 4, -1, 5, 5, 5, -1, 6, 6, 6, -1, 7, 7, 7, -1);
	for (; width >= 8; width -= 8, src += ALPHA ? 16 : 8, dst += 32)
	{
		__m128i input = ALPHA ? _mm_loadu_si128((const __m128i *)src) : _mm_loadl_epi64((const __m128i *)src);
		__m256i rgba = _mm256_shuffle_epi8(_mm256_broadcastsi128_si256(input), order);
		if constexpr (!ALPHA)
			rgba = _mm256_or_si256(rgba, _mm256_set1_epi32(-16777216));
		_mm256_storeu_si256((__m256i *)dst, rgba);
	}
	for (; width; --width, src += ALPHA ? 2 : 1, dst += 4)
	{
		dst[0] = dst[1] = dst[2] = src[0];
		dst[3] = ALPHA ? src[1] : 255;
	}
}

// Each 128-bit lane receives Y0..3, U0..3 and V0..3 in separate dwords.
__attribute__((target("avx2"))) static inline __m256i Channels(const unsigned char *row)
{
	const __m128i order = _mm_setr_epi8(2, 6, 10, 14, 1, 5, 9, 13, 0, 4, 8, 12, -1, -1, -1, -1);
	return _mm256_shuffle_epi8(_mm256_loadu_si256((const __m256i *)row), _mm256_broadcastsi128_si256(order));
}

__attribute__((target("avx2"))) static inline void Luma(__m256i a, __m256i b, unsigned char *out)
{
	__m256i pairs = _mm256_unpacklo_epi32(a, b);
	__m128i row = _mm_unpacklo_epi32(_mm256_castsi256_si128(pairs), _mm256_extracti128_si256(pairs, 1));
	_mm_storeu_si128((__m128i *)out, row);
}

// The conversion shader already scaled U and V. Sum four samples modulo 256,
// including on overflow, just like the original assignment to a byte.
__attribute__((target("avx2"))) static inline void Split420(const unsigned char *pixels, int width, int height,
                                                           unsigned char *planeY, unsigned char *planeU, unsigned char *planeV)
{
	const long long stride = (long long)width * 4;
	for (int y = 0; y + 1 < height; y += 2, pixels += 2 * stride, planeY += 2LL * width)
	{
		const unsigned char *upper = pixels, *lower = pixels + stride;
		unsigned char *upperY = planeY, *lowerY = planeY + width;
		int remaining = width;
		for (; remaining >= 16; remaining -= 16, upper += 64, lower += 64, upperY += 16, lowerY += 16)
		{
			__m256i a = Channels(upper), b = Channels(upper + 32);
			__m256i c = Channels(lower), d = Channels(lower + 32);
			Luma(a, b, upperY);
			Luma(c, d, lowerY);
			__m256i left = _mm256_add_epi8(a, c), right = _mm256_add_epi8(b, d);
			// Collect the U and V dwords of each four-pixel group in raster order.
			__m256i uv = _mm256_permutevar8x32_epi32(_mm256_blend_epi32(left,
			    _mm256_shuffle_epi32(right, _MM_SHUFFLE(2, 0, 0, 1)), 0x99),
			    _mm256_setr_epi32(1, 5, 0, 4, 2, 6, 3, 7));
			__m256i sums = _mm256_maddubs_epi16(uv, _mm256_set1_epi8(1));
			sums = _mm256_and_si256(sums, _mm256_set1_epi16(255));
			__m128i result = _mm_packus_epi16(_mm256_castsi256_si128(sums), _mm256_extracti128_si256(sums, 1));
			_mm_storel_epi64((__m128i *)planeU, result);
			_mm_storel_epi64((__m128i *)planeV, _mm_srli_si128(result, 8));
			planeU += 8;
			planeV += 8;
		}
		for (; remaining >= 2; remaining -= 2, upper += 8, lower += 8, upperY += 2, lowerY += 2)
		{
			upperY[0] = upper[2];
			upperY[1] = upper[6];
			lowerY[0] = lower[2];
			lowerY[1] = lower[6];
			*planeU++ = lower[5] + lower[1] + upper[5] + upper[1];
			*planeV++ = upper[0] + lower[4] + lower[0] + upper[4];
		}
	}
}
}
