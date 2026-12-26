// PCM16 gain and absolute level before the microphone block is split into Opus frames.
#pragma once

#include "enhanced/cpu.h"

namespace VoiceGain
{
__attribute__((target("avx2"))) static inline __m256i ScaleEight(const short *src, __m256 gain)
{
	__m256i pcm = _mm256_cvtepi16_epi32(_mm_loadu_si128((const __m128i *)src));
	return _mm256_cvttps_epi32(_mm256_mul_ps(_mm256_cvtepi32_ps(pcm), gain));
}

// voice_current_scaler is clamped to [0.5, 1.5]. Truncate before the signed
// saturating pack, matching the original cast even for negative fractions.
__attribute__((target("avx2"))) static inline float Apply(short *samples, int count, float scaler)
{
	const __m256 gain = _mm256_set1_ps(scaler);
	float level = 0;
	while (count >= 16)
	{
		const int n = count > 1024 ? 1024 : count & ~15;
		__m256i totals = _mm256_setzero_si256();
		for (int i = 0; i < n; i += 16)
		{
			__m256i a = ScaleEight(samples + i, gain);
			__m256i b = ScaleEight(samples + i + 8, gain);
			__m256i packed = _mm256_packs_epi32(a, b);
			_mm256_storeu_si256((__m256i *)(samples + i), _mm256_permute4x64_epi64(packed, 0xD8));
			// Treat abs(-32768) as unsigned 32768.
			__m256i magnitudes = _mm256_abs_epi16(packed);
			__m256i lo = _mm256_and_si256(magnitudes, _mm256_set1_epi32(65535));
			__m256i hi = _mm256_srli_epi32(magnitudes, 16);
			totals = _mm256_add_epi32(totals, _mm256_add_epi32(lo, hi));
		}
		__m128i sums = _mm_add_epi32(_mm256_castsi256_si128(totals), _mm256_extracti128_si256(totals, 1));
		sums = _mm_add_epi32(sums, _mm_srli_si128(sums, 8));
		int total = _mm_cvtsi128_si32(_mm_add_epi32(sums, _mm_srli_si128(sums, 4)));
		// All intermediate sums are integers. Above 2^24, preserve the exact
		// sequence of float roundings on the already clipped samples.
		if (total <= (1 << 24) && level <= (float)((1 << 24) - total))
			level += (float)total;
		else
			for (int i = 0; i < n; ++i)
				level += (float)__builtin_abs((int)samples[i]);
		samples += n;
		count -= n;
	}
	for (int i = 0; i < count; ++i)
	{
		float scaled = (float)samples[i] * scaler;
		samples[i] = (short)(scaled > 32767.0f ? 32767.0f : scaled < -32768.0f ? -32768.0f : scaled);
		level += (float)__builtin_abs((int)samples[i]);
	}
	return level;
}
}
