// Unconverted texture copies. Source and destination may have independent
// pitches (shadow updates) or just one may be tight (upload staging).
#pragma once

#include <string.h>
#include "enhanced/cpu.h"

namespace VkTransfer
{
using Pitch = unsigned long long;

template <unsigned int BYTES>
__attribute__((target("avx2"))) static inline void SmallRows(unsigned char *dst, Pitch dr, Pitch ds,
                                                            const unsigned char *src, Pitch sr, Pitch ss,
                                                            unsigned int rows, unsigned int depth)
{
	for (unsigned int z = 0; z < depth; ++z)
	{
		const unsigned char *in = src + z * ss;
		unsigned char *out = dst + z * ds;
		for (unsigned int y = 0; y < rows; ++y)
		{
			if constexpr (BYTES == 16)
				_mm_storeu_si128((__m128i *)(out + y * dr), _mm_loadu_si128((const __m128i *)(in + y * sr)));
			else
				for (unsigned int x = 0; x < BYTES; x += 32)
					_mm256_storeu_si256((__m256i *)(out + y * dr + x), _mm256_loadu_si256((const __m256i *)(in + y * sr + x)));
		}
	}
}

__attribute__((target("avx2"))) static inline void Copy(unsigned char *dst, Pitch dr, Pitch ds, const unsigned char *src,
                                                       Pitch sr, Pitch ss, unsigned int bytes, unsigned int rows, unsigned int depth)
{
	if (dr == bytes && sr == bytes)
	{
		Pitch slice = (Pitch)rows * bytes;
		if (depth == 1 || (ss == slice && ds == slice))
			return (void)memcpy(dst, src, slice * depth);
		for (unsigned int z = 0; z < depth; ++z)
			memcpy(dst + z * ds, src + z * ss, slice);
		return;
	}
	// A single light cell in the upload ring. Join two pitched source rows
	// per YMM store. A shadow update can have gaps in both buffers.
	if (bytes == 16 && dr == 16 && rows == 4 && depth == 4)
	{
		for (unsigned int z = 0; z < 4; ++z)
		{
			const unsigned char *in = src + z * ss;
			unsigned char *out = dst + z * ds;
			__m256i a = _mm256_loadu2_m128i((const __m128i *)(in + sr), (const __m128i *)in);
			__m256i b = _mm256_loadu2_m128i((const __m128i *)(in + 3 * sr), (const __m128i *)(in + 2 * sr));
			_mm256_storeu_si256((__m256i *)out, a);
			_mm256_storeu_si256((__m256i *)(out + 32), b);
		}
		return;
	}
	if (bytes == 16)
		return SmallRows<16>(dst, dr, ds, src, sr, ss, rows, depth);
	if (bytes == 32)
		return SmallRows<32>(dst, dr, ds, src, sr, ss, rows, depth);
	if (bytes == 64)
		return SmallRows<64>(dst, dr, ds, src, sr, ss, rows, depth);
	for (unsigned int z = 0; z < depth; ++z)
		for (unsigned int y = 0; y < rows; ++y)
			memcpy(dst + z * ds + y * dr, src + z * ss + y * sr, bytes);
}
}
