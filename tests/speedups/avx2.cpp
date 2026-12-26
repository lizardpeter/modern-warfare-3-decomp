// Standalone checks for the enhanced CPU kernels. No Store exe, GPU or Vulkan SDK needed.
// clang++ -std=c++17 -O2 -ffp-contract=off -Iinclude -Ienhanced/include tests/speedups/avx2.cpp -o /tmp/iw5-avx2
#include <cassert>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#include "../../enhanced/gfx_d3d/r_model_skin.cpp"
#include "../../enhanced/gfx_vk/engine/vk_constant_mask.h"
#include "../../enhanced/gfx_vk/engine/vk_pixels.h"

using Byte = unsigned char;
using Bytes = std::vector<Byte>;

// Scalar reference for the two packing passes in 1401F0600. Preserve the
// intermediate 16-bit digits so this exercises the SIMD shortcut independently.
static unsigned int PackFour(unsigned long long value)
{
	unsigned int result = 0;
	for (int i = 0; i < 4; ++i, value >>= 16)
	{
		unsigned int digit = value & 65535;
		result |= (digit > 255 ? 255 : digit) << (8 * i);
	}
	return result;
}

static unsigned long long PackReference(const int *values)
{
	unsigned long long result = 0;
	for (int i = 0; i < 8; i += 2)
	{
		unsigned long long pair = ((unsigned long long)values[i + 1] << 32) + (unsigned long long)values[i];
		result |= (unsigned long long)PackFour(PackFour(pair)) << (8 * i);
	}
	return result;
}

__attribute__((target("avx2"))) static void TestNormals(std::mt19937 &random)
{
	const int edges[] = {-2147483647 - 1, -65537, -65536, -256, -1, 0, 1, 254, 255, 256, 257, 65535, 65536, 2147483647};
	int values[8];
	for (int a : edges)
		for (int b : edges)
		{
			for (int i = 0; i < 8; ++i)
				values[i] = i & 1 ? b : a;
			assert(R_PackNormals(_mm256_loadu_si256((const __m256i *)values)) == PackReference(values));
		}
	for (int i = 0; i < 100000; ++i)
	{
		for (int &v : values)
			v = i & 1 ? (int)random() : (int)(random() % 600) - 200;
		assert(R_PackNormals(_mm256_loadu_si256((const __m256i *)values)) == PackReference(values));
	}
}

static void TestMasks(std::mt19937 &random)
{
	unsigned int read[8], copied[8];
	for (unsigned int n = 0; n <= 256; ++n)
	{
		VkConstantMask::Prefix(n, copied);
		for (unsigned int bit = 0; bit < 256; ++bit)
		{
			memset(read, 0, sizeof(read));
			read[bit / 32] = 1u << (bit % 32);
			assert(VkConstantMask::Missing(read, copied) == (bit >= n));
		}
	}
	for (int i = 0; i < 10000; ++i)
	{
		unsigned int missing = 0;
		for (int j = 0; j < 8; ++j)
		{
			copied[j] = random();
			read[j] = random() & (i & 1 ? copied[j] : ~0u);
			missing |= read[j] & ~copied[j];
		}
		assert(VkConstantMask::Missing(read, copied) == (missing != 0));
	}
}

static void TestRegisters(std::mt19937 &random)
{
	float values[256][4] = {}, reference[256][4] = {}, input[256][4];
	unsigned int copied[8], expected[8];
	for (unsigned int first = 0; first <= 257; ++first)
		for (unsigned int pattern = 0; pattern < 32; ++pattern)
		{
			unsigned int count = pattern < 16 ? 4 : random() % 257;
			unsigned int used = first >= 256 ? 0 : count > 256 - first ? 256 - first : count;
			for (int i = 0; i < 8; ++i)
				expected[i] = copied[i] = pattern < 16 ? ~0u : random();
			for (unsigned int i = 0; i < used; ++i)
			{
				unsigned int c = first + i;
				memcpy(input[i], reference[c], 16);
				if (pattern & (1u << (i % 4)))
				{
					unsigned int bits = i % 2 ? 0x80000000u : 0x7FC00000u | (random() & 0xFFFF);
					memcpy(&input[i][random() % 4], &bits, 4);
				}
				if (memcmp(input[i], reference[c], 16))
				{
					memcpy(reference[c], input[i], 16);
					expected[c / 32] &= ~(1u << (c % 32));
				}
			}
			VkConstantMask::Set(values, copied, first, input[0], count);
			assert(!memcmp(reference, values, sizeof(values)));
			assert(!memcmp(expected, copied, sizeof(copied)));
		}
}

static void TestPixels(std::mt19937 &random)
{
	for (int n = 1; n <= 512; ++n)
	{
		const int pad = 1 + n % 31;
		for (int step : {1, 2})
		{
			Bytes row(pad + step * n), out(pad + 4 * n, 0xAC), ref = out;
			for (Byte &v : row)
				v = (Byte)random();
			for (int x = 0; x < n; ++x)
			{
				memset(ref.data() + pad + 4 * x, row[pad + x * step], 3);
				ref[pad + 4 * x + 3] = step == 1 ? 255 : row[pad + 2 * x + 1];
			}
			if (step == 1)
				VkPixels::ExpandRow<false>(row.data() + pad, out.data() + pad, n);
			else
				VkPixels::ExpandRow<true>(row.data() + pad, out.data() + pad, n);
			assert(out == ref);
		}
		int width = n * 2, height = 2 + n % 5 * 2, size = width * height;
		Bytes pixels(pad + 4 * size), y(pad + size, 0xAC), u(pad + size / 4, 0xAC), v = u;
		Bytes refY = y, refU = u, refV = v;
		for (Byte &value : pixels)
			value = n % 17 ? (Byte)random() : 255;
		for (int i = 0; i < size; ++i)
			refY[pad + i] = pixels[pad + 4 * i + 2];
		for (int i = 0; i < size / 4; ++i)
		{
			const Byte *top = pixels.data() + pad + 8 * ((i / n) * width + i % n);
			const Byte *bottom = top + 4 * width;
			refU[pad + i] = top[1] + top[5] + bottom[1] + bottom[5];
			refV[pad + i] = top[0] + top[4] + bottom[0] + bottom[4];
		}
		VkPixels::Split420(pixels.data() + pad, width, height, y.data() + pad, u.data() + pad, v.data() + pad);
		assert(y == refY && u == refU && v == refV);
	}
}

int main()
{
	if (!Enhanced_CpuHasAVX2())
		return fprintf(stderr, "Enhanced multiplayer requires AVX2.\n"), 1;
	std::mt19937 random(0x495735);
	TestNormals(random);
	TestMasks(random);
	TestRegisters(random);
	TestPixels(random);
	puts("AVX2 normal packing, shader registers and masks, L8/A8L8 and capture passed");
}
