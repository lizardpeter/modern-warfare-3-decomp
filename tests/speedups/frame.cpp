// Standalone frame and microphone checks. Run with tests/speedups/run.py --standalone.
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#include "../../enhanced/groupvoice/voice_gain.h"
#include "../../enhanced/gfx_vk/engine/vk_light_volume.h"
#include "../../enhanced/gfx_vk/engine/vk_transfer.h"
#include "../../enhanced/gfx_vk/gfx_device.h"

using Bytes = std::vector<unsigned char>;

static float ReferenceGain(short *samples, int count, float gain)
{
	float level = 0;
	for (int i = 0; i < count; ++i)
	{
		float scaled = (float)samples[i] * gain;
		samples[i] = (short)(scaled > 32767.0f ? 32767.0f : scaled < -32768.0f ? -32768.0f : scaled);
		level += (float)(samples[i] < 0 ? -samples[i] : samples[i]);
	}
	return level;
}

static void CheckGain(std::mt19937 &rng)
{
	for (float gain : {0.5f, 0.7001f, 0.9999f, 1.0f, 1.125f, 1.5f})
	{
		for (int n : {1, 7, 15, 16, 17, 31, 32, 47, 480, 511, 512, 513, 959, 960, 961, 1023, 1024, 1025, 2049, 65536})
			for (int pattern = 0; pattern < 4; ++pattern)
			{
				int pad = 1 + rng() % 16;
				std::vector<short> in(n + pad, 0x1234);
				for (int i = 0; i < n; ++i)
					in[i + pad] = pattern == 0 ? (short)rng() : pattern == 1 ? (i & 1 ? 32767 : -32768)
					              : pattern == 2 ? (short)(i - 32768) : (short)(rng() % 1024 - 512);
				auto ref = in;
				float expected = ReferenceGain(ref.data() + pad, n, gain);
				float actual = VoiceGain::Apply(in.data() + pad, n, gain);
				assert(in == ref && actual == expected);
			}
	}
}

static unsigned int CheckRuns(const std::vector<unsigned short> &handles)
{
	VkLightVolume::Changed dirty;
	Bytes expected(65536), seen(65536);
	for (auto index : handles)
	{
		dirty.Mark(index);
		expected[index] = 1;
	}
	unsigned int calls = 0;
	dirty.Runs([&](unsigned int x, unsigned int y, unsigned int width) {
		assert(width && !(x % 4 || y % 4 || width % 4) && x + width <= 256 && y < 4096);
		unsigned int at = y / 4 * 64 + x / 4;
		assert(!x || !expected[at - 1]);
		assert(x + width == 256 || !expected[at + width / 4]);
		for (unsigned int i = 0; i < width / 4; ++i)
			++seen[at + i];
		++calls;
	});
	assert(seen == expected);
	return calls;
}

static void CheckLighting(std::mt19937 &rng)
{
	assert(CheckRuns({}) == 0);
	assert(CheckRuns({0, 63, 64, 65, 66, 63, 65535, 65534}) == 4);
	std::vector<unsigned short> indices;
	for (unsigned int i = 0; i < 65536; ++i)
		indices.push_back((unsigned short)i);
	std::shuffle(indices.begin(), indices.end(), rng);
	assert(CheckRuns(indices) == 1024);
	for (int trial = 0; trial < 128; ++trial)
	{
		indices.resize(rng() % 2048);
		for (auto &i : indices)
			i = (unsigned short)(rng() % (trial % 2 ? 1024 : 65536));
		CheckRuns(indices);
		int row = 16 + rng() % 2048, slice = row * 4 + rng() % 128;
		unsigned int color = rng();
		int offsets[64];
		VkLightVolume::Offsets(offsets, row, slice);
		Bytes dst(1 + 3 * slice + 3 * row + 16, 0xCA), ref = dst;
		for (int i = 0; i < 64; ++i)
		{
			int offset = i / 16 * slice + i / 4 % 4 * row + i % 4 * 4;
			assert(offsets[i] == offset);
			memcpy(ref.data() + 1 + offset, &color, 4);
		}
		VkLightVolume::Fill(dst.data() + 1, row, slice, color);
		assert(ref == dst);
	}
}

static void CheckTransfers(std::mt19937 &rng)
{
	for (unsigned int width : {1, 3, 4, 8, 15, 16, 17, 31, 32, 33, 48, 63, 64, 65, 128, 256, 1024})
		for (int layout = 0; layout < 64; ++layout)
		{
			unsigned int rows = 1 + rng() % 9, depth = 1 + rng() % 5;
			if (layout >= 48)
				rows = depth = 4;  // force the 4x4x4 light cell with all pitch combinations
			unsigned int sr = width + (layout & 1 ? 53 : 0), dr = width + (layout & 2 ? 97 : 0);
			unsigned int ss = rows * sr + (layout & 4 ? 61 : 0), ds = rows * dr + (layout & 8 ? 17 : 0);
			unsigned int a = rng() % 32, b = rng() % 32;
			Bytes src(a + (depth - 1) * ss + (rows - 1) * sr + width);
			Bytes dst(b + (depth - 1) * ds + (rows - 1) * dr + width, 0xCD), ref = dst;
			for (auto &v : src)
				v = (unsigned char)rng();
			for (unsigned int z = 0; z < depth; ++z)
				for (unsigned int y = 0; y < rows; ++y)
					memcpy(ref.data() + b + z * ds + y * dr, src.data() + a + z * ss + y * sr, width);
			VkTransfer::Copy(dst.data() + b, dr, ds, src.data() + a, sr, ss, width, rows, depth);
			assert(ref == dst);
		}
}

static void CheckBindings(std::mt19937 &rng)
{
	GfxVkShaderBinding entries[GFXVK_BINDINGS] = {};
	VkDeviceSize offsets[GFXVK_CONSTANT_SLOTS];
	for (u32 i = 0; i < GFXVK_CONSTANT_SLOTS; ++i)
		offsets[i] = i * 256;
	for (u32 mask = 0; mask < 65536; ++mask)
	{
		u32 count = mask % (GFXVK_BINDINGS + 1);
		for (u32 i = 0; i < count; ++i)
		{
			entries[i].binding = i;
			entries[i].type = i < 16 ? (mask & (1u << i) ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER)
			    : i < 32 ? VK_DESCRIPTOR_TYPE_SAMPLER : i >= 96 ? VK_DESCRIPTOR_TYPE_STORAGE_IMAGE
			    : (rng() & 1) ? VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE : VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
		}
		GfxVkBindingIndex index;
		index.Build(entries, count);
		u32 actual[GFXVK_CONSTANT_SLOTS];
		u32 n = index.Offsets(offsets, actual), images = 0, dynamic = 0;
		for (u32 i = 0; i < count; ++i)
		{
			if (entries[i].type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC)
			{
				assert(dynamic < n && actual[dynamic] == offsets[i]);
				++dynamic;
			}
			if (entries[i].type == VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE || entries[i].type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE)
			{
				assert(images < index.imageCount && index.images[images] == i);
				++images;
			}
		}
		assert(images == index.imageCount && dynamic == n);
	}
}

// Alternate order every round. Report medians, with the same buffers on both sides.
template <typename Before, typename After>
static void Measure(const char *name, int iterations, Before before, After after)
{
	double times[2][11];
	for (int round = 0; round < 11; ++round)
		for (int turn = 0; turn < 2; ++turn)
		{
			int side = turn ^ (round & 1);
			auto start = std::chrono::steady_clock::now();
			for (int i = 0; i < iterations; ++i)
			{
				if (side)
					after();
				else
					before();
				asm volatile("" ::: "memory");
			}
			auto elapsed = std::chrono::steady_clock::now() - start;
			times[side][round] = std::chrono::duration<double, std::nano>(elapsed).count() / iterations;
		}
	for (auto &side : times)
		std::sort(side, side + 11);
	printf("%-30s %8.1f -> %8.1f ns (%4.2fx)\n", name, times[0][5], times[1][5], times[0][5] / times[1][5]);
}

static void Bench(std::mt19937 &rng)
{
	std::vector<short> pcm(960);
	for (auto &sample : pcm)
		sample = (short)(rng() % 8192 - 4096);
	volatile float meter, gain = 1.0f;
	Measure("960 PCM samples at unity", 5000,
	        [&] { meter = ReferenceGain(pcm.data(), 960, gain); },
	        [&] { meter = VoiceGain::Apply(pcm.data(), 960, gain); });

	Bytes src(4 * 65536), dst(4 * 65536);
	for (auto &v : src)
		v = (unsigned char)rng();
	int offsets[64];
	VkLightVolume::Offsets(offsets, 1024, 65536);
	Measure("solid 4x4x4 model light", 100000,
	        [&] {
		        unsigned int color = 0xFF337722;
		        for (int at : offsets)
			        __builtin_memcpy(dst.data() + at, &color, 4);
	        },
	        [&] { VkLightVolume::Fill(dst.data(), 1024, 65536, 0xFF337722); });
	for (unsigned int bytes : {16, 32, 64, 1024})
	{
		char label[60];
		snprintf(label, sizeof(label), "stage 16 rows x %u bytes", bytes);
		Measure(label, 20000,
		        [&] {
			        for (int z = 0; z < 4; ++z)
				        for (int y = 0; y < 4; ++y)
					        memcpy(dst.data() + (4 * z + y) * bytes, src.data() + z * 65536 + y * 1024, bytes);
		        },
		        [&] { VkTransfer::Copy(dst.data(), bytes, 4 * bytes, src.data(), 1024, 65536, bytes, 4, 4); });
	}
}

int main(int argc, char **argv)
{
	if (!Enhanced_CpuHasAVX2())
		return 1;
	std::mt19937 rng(0x31415926);
	CheckGain(rng);
	CheckLighting(rng);
	CheckTransfers(rng);
	CheckBindings(rng);
	if (argc == 2 && !strcmp(argv[1], "bench"))
		Bench(rng);
	puts("PCM16, model lighting, texture transfers and shader bindings passed");
}
