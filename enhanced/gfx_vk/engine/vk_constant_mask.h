// One bit per SM3 float register. All 256 bits fit in one AVX2 register.
#pragma once

#include "enhanced/cpu.h"

namespace VkConstantMask
{
__attribute__((target("avx2"))) static inline bool Missing(const unsigned int *read, const unsigned int *copied)
{
	return !_mm256_testc_si256(_mm256_loadu_si256((const __m256i *)copied), _mm256_loadu_si256((const __m256i *)read));
}

__attribute__((target("avx2"))) static inline void Prefix(unsigned int count, unsigned int *bits)
{
	// Shifts of 32 or more produce zero. Inverting gives a full word for
	// every register group before the boundary, including an exact multiple of 32.
	__m256i first = _mm256_setr_epi32(0, 32, 64, 96, 128, 160, 192, 224);
	__m256i n = _mm256_set1_epi32((int)count);
	__m256i shift = _mm256_sub_epi32(_mm256_max_epu32(n, first), first);
	__m256i ones = _mm256_set1_epi32(-1);
	_mm256_storeu_si256((__m256i *)bits, _mm256_xor_si256(_mm256_sllv_epi32(ones, shift), ones));
}

// One float4 per register. Compare their bits so signed zero and different
// NaN payloads count as changes. Only invalidate rows that actually changed.
__attribute__((target("avx2"))) static inline void SetGroups(float (*values)[4], unsigned int *copied,
                                                            unsigned int first, const float *src, unsigned int count)
{
	for (; count >= 4; count -= 4, first += 4, src += 16)
	{
		__m256i a = _mm256_loadu_si256((const __m256i *)src);
		__m256i b = _mm256_loadu_si256((const __m256i *)(src + 8));
		__m256i x = _mm256_cmpeq_epi32(a, _mm256_loadu_si256((const __m256i *)values[first]));
		__m256i y = _mm256_cmpeq_epi32(b, _mm256_loadu_si256((const __m256i *)values[first + 2]));
		// Four comparison words per row. Pack produces rows 0,2,1,3.
		__m256i rows = _mm256_permute4x64_epi64(_mm256_packs_epi32(x, y), 0xD8);
		__m256i same = _mm256_cmpeq_epi64(rows, _mm256_set1_epi32(-1));
		unsigned int changed = 15u ^ _mm256_movemask_pd(_mm256_castsi256_pd(same));
		if (!changed)
			continue;
		_mm256_storeu_si256((__m256i *)values[first], a);
		_mm256_storeu_si256((__m256i *)values[first + 2], b);
		unsigned long long mask = (unsigned long long)changed << (first % 32);
		copied[first / 32] &= ~(unsigned int)mask;
		if (mask >> 32)
			copied[first / 32 + 1] &= ~(unsigned int)(mask >> 32);
	}
}

// Short literal updates stay in the caller. Consume only groups of four registers
// in the vector loop and clip a final partial write at c255.
static inline void Set(float (*values)[4], unsigned int *copied, unsigned int first, const float *src, unsigned int count)
{
	if (count >= 4 && first <= 252)
	{
		unsigned int rows = (count < 256 - first ? count : 256 - first) & ~3u;
		SetGroups(values, copied, first, src, rows);
		first += rows;
		src += 4 * rows;
		count -= rows;
	}
	for (unsigned int i = 0; i < count && first + i < 256; ++i)
	{
		unsigned int c = first + i;
		if (!__builtin_memcmp(values[c], src + i * 4, 16))
			continue;
		__builtin_memcpy(values[c], src + i * 4, 16);
		copied[c / 32] &= ~(1u << (c % 32));
	}
}
}
