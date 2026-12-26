// Exercise the private probe loop directly. The linker discards the driver paths.
#include <algorithm>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>
#include "vk_pipeline.cpp"

static constexpr u32 count = PIPELINE_TABLE / 2;
static GfxVkPipeline entries[count];
static GfxVkPipeline *original[PIPELINE_TABLE];
static GfxVkPipelineKey queries[count];

__attribute__((noinline)) static GfxVkPipeline *Reference(const GfxVkPipelineKey *key, u32 *slot)
{
	u32 hash = 2166136261u;
	for (u32 i = 0; i < sizeof(*key); i += 4)
	{
		u32 word;
		__builtin_memcpy(&word, (const unsigned char *)key + i, 4);
		hash = (hash ^ word) * 16777619u;
		hash ^= hash >> 15;
	}
	for (*slot = hash & (PIPELINE_TABLE - 1);; *slot = (*slot + 1) & (PIPELINE_TABLE - 1))
	{
		auto entry = __atomic_load_n(&original[*slot], __ATOMIC_ACQUIRE);
		if (!entry || !memcmp(&entry->key, key, sizeof(*key)))
			return entry;
	}
}

__attribute__((target("avx2"))) static void CheckBits()
{
	// Cross every possible 32-byte alignment of a naturally aligned key.
	alignas(32) GfxVkPipelineKey keys[8] = {};
	for (auto &key : keys)
	{
		const PipelineWords zero(&key);
		assert(zero.Matches(&key));
		for (u32 bit = 0; bit < sizeof(key) * 8; ++bit)
		{
			unsigned char &byte = ((unsigned char *)&key)[bit / 8];
			byte ^= 1u << (bit % 8);
			assert(!zero.Matches(&key));
			byte = 0;
		}
	}
	// Force a collision in the very last slot and probe through slot zero.
	GfxVkPipelineKey key = {};
	while (PipelineWords(&key).Bucket() != PIPELINE_TABLE - 1)
	{
		++key.blend;
		assert(key.blend < 2000000);
	}
	s_pipelines[PIPELINE_TABLE - 1] = &entries[0];
	u32 slot;
	assert(!Find(&key, &slot) && slot == 0);
	entries[1].key = key;
	s_pipelines[0] = &entries[1];
	assert(Find(&key, &slot) == &entries[1] && slot == 0);
	s_pipelines[0] = s_pipelines[PIPELINE_TABLE - 1] = nullptr;
}

template<auto lookup> static double Time(u32 size)
{
	using Clock = std::chrono::steady_clock;
	double samples[9];
	for (double &sample : samples)
	{
		const auto start = Clock::now();
		for (u32 i = 0; i < count * 8; i++)
		{
			u32 slot;
			auto entry = lookup(&queries[i & (size - 1)], &slot);
			asm volatile("" : : "r"(entry), "r"(slot) : "memory");
		}
		sample = std::chrono::duration<double, std::nano>(Clock::now() - start).count() / (count * 8);
	}
	std::sort(samples, samples + 9);
	return samples[4];
}

__attribute__((target("avx2"))) static void CheckTable(bool sparse, bool bench)
{
	memset(original, 0, sizeof(original));
	memset(s_pipelines, 0, sizeof(s_pipelines));
	u32 probes = 0;
	for (u32 i = 0; i < count; i++)
	{
		GfxVkPipelineKey key = {};
		if (sparse)
			key.shaders[GFXVK_PS] = i << 16;
		else
		{
			key.shaders[GFXVK_VS] = 1 + (i >> 10);
			key.shaders[GFXVK_PS] = 40 + ((i >> 5) & 31);
			key.vertexLayout = 80 + (i >> 11);
			key.blend = 100 + (i & 7);
			key.colorCount = 1;
			key.colorFormats[0] = (i & 8) ? VK_FORMAT_R16G16B16A16_SFLOAT : VK_FORMAT_R8G8B8A8_UNORM;
			key.pixelVariant.srgbWrite = (i >> 4) & 1;
		}
		entries[i].key = key;
		u32 slot;
		assert(!Reference(&key, &slot));
		original[slot] = &entries[i];
		assert(!Find(&key, &slot));
		probes += 1 + ((slot - PipelineWords(&key).Bucket()) & (PIPELINE_TABLE - 1));
		__atomic_store_n(&s_pipelines[slot], &entries[i], __ATOMIC_RELEASE);
	}
	assert(probes < 2 * count);
	printf("%s keys at half capacity: %.3f probes/hit\n", sparse ? "high-bit" : "draw", double(probes) / count);
	for (u32 i = 0; i < count; i++)
	{
		auto &key = queries[i];
		key = entries[i].key;
		u32 a, b;
		assert(Find(&key, &a) == &entries[i] && Reference(&key, &b) == &entries[i]);
		key.pixelVariant.wide = 1;
		assert(!Find(&key, &a) && !Reference(&key, &b));
		key.pixelVariant.wide = 0;
	}
	if (bench)
	{
		std::mt19937 rng(2026);
		for (u32 size : {256u, count})
		{
			std::shuffle(queries, queries + size, rng);
			printf("%u shuffled keys, ns/hit: scalar %.2f AVX2 %.2f\n", size, Time<Reference>(size), Time<Find>(size));
		}
	}
}

int main(int argc, char **)
{
	CheckBits();
	CheckTable(true, false);
	CheckTable(false, argc > 1);
}
