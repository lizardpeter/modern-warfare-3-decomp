// A model owns one 4 x 4 x 4 cell. Its 16-bit index addresses 64 cells across
// and up to 1024 rows. The texture is locked until all patches have run.
#pragma once

#include "enhanced/cpu.h"

namespace VkLightVolume
{
struct Changed
{
	using Word = unsigned long long;
	Word used[16] = {};
	Word columns[1024];  // initialized on first use of each row

	void Mark(unsigned short index)
	{
		unsigned int row = index >> 6;
		Word &rows = used[row >> 6];
		Word bit = 1ull << (row & 63);
		Word column = 1ull << (index & 63);
		if (!(rows & bit))
		{
			rows |= bit;
			columns[row] = column;
		}
		else
			columns[row] |= column;
	}

	// Only coalesce adjacent cells. A gap may hold data owned by the GPU.
	template <typename Emit> void Runs(Emit emit) const
	{
		for (unsigned int group = 0; group < 16; ++group)
			for (Word rows = used[group]; rows; rows &= rows - 1)
			{
				unsigned int row = 64 * group + __builtin_ctzll(rows);
				Word bits = columns[row];
				while (bits)
				{
					unsigned int start = __builtin_ctzll(bits);
					Word after = bits + (1ull << start);  // carry past this run, including bit 63
					unsigned int end = after ? __builtin_ctzll(after) : 64;
					emit(start * 4, row * 4, (end - start) * 4);
					bits &= after;
				}
			}
	}
};

__attribute__((target("avx2"))) static inline void Offsets(int *out, int rowPitch, int slicePitch)
{
	__m256i x = _mm256_setr_epi32(0, 4, 8, 12, 0, 4, 8, 12);
	__m256i y = _mm256_inserti128_si256(_mm256_setzero_si256(), _mm_set1_epi32(rowPitch), 1);
	__m256i first = _mm256_add_epi32(x, y);
	__m256i second = _mm256_add_epi32(first, _mm256_set1_epi32(2 * rowPitch));
	for (int z = 0; z < 4; ++z)
	{
		__m256i slice = _mm256_set1_epi32(z * slicePitch);
		_mm256_storeu_si256((__m256i *)(out + 16 * z), _mm256_add_epi32(first, slice));
		_mm256_storeu_si256((__m256i *)(out + 16 * z + 8), _mm256_add_epi32(second, slice));
	}
}

// Each 16-byte row can be separated by a pitch. A wider store would overwrite
// the next model. No readback or per-texel offset lookup is needed.
__attribute__((target("avx2"))) static inline void Fill(unsigned char *dst, unsigned int rowPitch,
                                                       unsigned int slicePitch, unsigned int color)
{
	__m128i rgba = _mm_set1_epi32((int)color);
	for (unsigned int z = 0; z < 4; ++z)
		for (unsigned int y = 0; y < 4; ++y)
			_mm_storeu_si128((__m128i *)(dst + z * slicePitch + y * rowPitch), rgba);
}
}
