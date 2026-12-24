// What the processor can do, for the code with an AVX2 path (enhanced/gfx_d3d).
#pragma once

#include <immintrin.h>
// For Windows clang's immintrin.h leaves out what the whole file isn't compiled for; ours is for one function at a time.
#include <tmmintrin.h>
#include <smmintrin.h>
#include <avxintrin.h>
#include <avx2intrin.h>

// AVX2, and an operating system that keeps the upper halves of the YMM registers.
inline bool Enhanced_CpuHasAVX2()
{
	unsigned int a, b, c, d;
	__asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(0), "c"(0));
	if (a < 7)
		return false;
	__asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(1), "c"(0));
	if ((c & 0x18000000) != 0x18000000)  // OSXSAVE, AVX
		return false;
	unsigned int low, high;
	__asm__ volatile("xgetbv" : "=a"(low), "=d"(high) : "c"(0));
	if ((low & 6) != 6)
		return false;
	__asm__ volatile("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "a"(7), "c"(0));
	return (b & 0x20) != 0;
}
