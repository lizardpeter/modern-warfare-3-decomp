// The Store executable's own code, called from a Linux program: its image at its address, and Microsoft's calling
// convention. Only for functions that call nothing outside the exe and keep nothing in thread-local storage.
#pragma once
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <sys/mman.h>
#include <time.h>

#define EXE_FN __attribute__((ms_abi))

// image: the exe as loaded (run.py writes it), from its base address
inline void LoadExe(const char *path)
{
	const uintptr_t base = 0x140000000;
	FILE *f = fopen(path, "rb");
	if (!f)
		exit(fprintf(stderr, "%s: can't open\n", path));
	fseek(f, 0, SEEK_END);
	size_t size = ftell(f);
	rewind(f);
	void *at = mmap((void *)base, size, PROT_READ | PROT_WRITE | PROT_EXEC,
	                MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE | MAP_NORESERVE, -1, 0);
	if (at != (void *)base || fread(at, 1, size, f) != size)
		exit(fprintf(stderr, "can't place the exe at %#lx\n", (unsigned long)base));
	fclose(f);
}

struct Random
{
	uint64_t s;
	uint64_t Next()
	{
		s ^= s << 13;
		s ^= s >> 7;
		return s ^= s << 17;
	}
	unsigned Below(unsigned n) { return (unsigned)((Next() >> 20) % n); }
	float Unit() { return (float)(Next() >> 40) * (2.0f / (1 << 24)) - 1.0f; }  // -1 to 1
};

inline double Seconds()
{
	timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + (double)t.tv_nsec * 1e-9;
}
