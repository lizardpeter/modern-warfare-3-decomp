// R_SkinXSurfaceSkinned (Store 1401EF0B0) beside enhanced/gfx_d3d/r_model_skin.cpp (P0055): every byte written, and
// with "bench" how long each takes.
//
// A graphics card's memory joins the original's two kinds of store to one vertex; ordinary memory (what a program has
// here) doesn't, and throws the line out between them. So the bench is run twice: as the code is, which is what a model
// skinned to ordinary memory costs, and with plain stores on both sides (-DPLAIN_STORES), which leaves the arithmetic.
#include "exe.h"
#include <immintrin.h>
#ifdef PLAIN_STORES
#define _mm_stream_ps _mm_store_ps
#define _mm_stream_si128 _mm_store_si128
#endif
#include "../../enhanced/gfx_d3d/r_model_skin.cpp"
#include <cmath>

typedef void EXE_FN Original(const void *, const void *, const void *, void *, void *);

enum { MAX_VERTS = 4096, BONES = 64 };
alignas(64) static float s_bones[BONES][16];
alignas(64) static GfxPackedVertex s_verts[MAX_VERTS], s_out[2][MAX_VERTS + 2];
static unsigned short s_blend[MAX_VERTS * 7];
static unsigned long long s_kept[MAX_VERTS], s_keep[2][MAX_VERTS + 2];
static XRigidVertList s_lists[BONES];
static Random s_random = {0x9E3779B97F4A7C15};

// A unit direction uses 63 as its packed length. Use a separate generator to
// keep the models and bone weights identical between the benchmark profiles.
static unsigned int UnitDirection(Random &rng)
{
	float x = rng.Unit(), y = rng.Unit(), z = rng.Unit();
	float length = sqrtf(x * x + y * y + z * z);
	if (!length)
		return 0x3F7F7FFE;
	float scale = 127.0f / length;
	return 0x3F000000u | (unsigned int)(x * scale + 127.5f) | ((unsigned int)(y * scale + 127.5f) << 8)
	       | ((unsigned int)(z * scale + 127.5f) << 16);
}

static void UnitNormals(int count)
{
	Random rng = {0xA17D58B9C37E6D5Full};
	for (int i = 0; i < count; ++i)
	{
		unsigned long long normal = UnitDirection(rng);
		s_verts[i].normalTangent = normal | ((unsigned long long)UnitDirection(rng) << 32);
	}
}

// scale 1: bones as the game has them; else also what turns normals out of a byte's range
static void MakeModel(XSurfaceSkin *surf, int verts, bool deformed, float scale, const int *counts = nullptr)
{
	for (auto &m : s_bones)
	{
		float q[4], len = 0;
		for (float &v : q)
			v = s_random.Unit(), len += v * v;
		len = 1.0f / sqrtf(len);
		for (float &v : q)
			v *= len;
		float x = q[0], y = q[1], z = q[2], w = q[3];
		float r[16] = {1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0,
		               2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0,
		               2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0,
		               s_random.Unit() * 3000, s_random.Unit() * 3000, s_random.Unit() * 300, 1};
		for (int i = 0; i < 12; ++i)
			r[i] *= scale;
		if (scale != 1)
			r[15] = s_random.Unit() * scale;
		memcpy(m, r, sizeof(r));
	}
	for (int i = 0; i < verts; ++i)
	{
		GfxPackedVertex *v = &s_verts[i];
		for (float &p : v->xyz)
			p = s_random.Unit() * 40;
		v->binormalSign = s_random.Below(2) ? 1.0f : -1.0f;
		v->colorTexCoord = s_random.Next();
		// the byte 63 is a length of one; others are what the packer picked for precision
		v->normalTangent = s_random.Next();
		if (s_random.Below(2))
			v->normalTangent = (v->normalTangent & 0x00FFFFFF00FFFFFFull) | 0x3F0000003F000000ull;
		s_kept[i] = s_random.Next();
	}
	memset(surf, 0, sizeof(*surf));
	*(unsigned char *)&surf->deformed = deformed ? 0x40 : 0;
	surf->vertCount = (unsigned short)verts;
	surf->verts0 = s_verts;
	surf->vertsBlend = s_blend;
	surf->vertList = s_lists;
	if (deformed)
	{
		unsigned short *b = s_blend;
		int left = verts;
		for (int kind = 0; kind < 4; ++kind)
		{
			int count = counts ? counts[kind] : kind == 3 ? left : (int)s_random.Below(left + 1);
			surf->blendCount[kind] = (short)count;
			left -= count;
			for (; count; --count)
			{
				*b++ = (unsigned short)(s_random.Below(BONES) * 0x40);
				for (int i = 0; i < kind; ++i)
				{
					*b++ = (unsigned short)(s_random.Below(BONES) * 0x40);
					*b++ = (unsigned short)s_random.Below(0x10000 / kind);
				}
			}
		}
	}
	else
		for (int left = verts; left && surf->vertListCount < BONES; ++surf->vertListCount)
		{
			int count = surf->vertListCount == BONES - 1 ? left : (int)s_random.Below(left + 1);
			s_lists[surf->vertListCount] = {(unsigned short)(s_random.Below(BONES) * 0x40), (unsigned short)count, {}};
			left -= count;
		}
}

int main(int argc, char **argv)
{
	if (!Enhanced_CpuHasAVX2())
		return fprintf(stderr, "Enhanced multiplayer requires AVX2.\n"), 1;
	LoadExe(argv[1]);
	Original *original = (Original *)0x1401EF0B0;
#ifdef PLAIN_STORES
	for (unsigned char *p = (unsigned char *)0x1401EB030; p < (unsigned char *)0x1401F0600; ++p)
		if (p[0] == 0x0F && p[1] == 0x2B)  // movntps: movaps
			p[1] = 0x29;
#endif
	if (argc > 2 && !strcmp(argv[2], "bench"))
	{
		const Random seed = s_random;
		for (int profile = 0; profile < 2; ++profile)
		{
			printf("%s\n", profile ? "random packed directions (stress)" : "unit directions");
			s_random = seed;
			for (int deformed = 0; deformed < 2; ++deformed)
				for (int mode = 0; mode < 3; ++mode)
				{
					XSurfaceSkin surf;
					const int counts[] = {900, 700, 300, 100};
					MakeModel(&surf, 2000, deformed, 1, counts);
					if (!profile)
						UnitNormals(2000);
					const void *in = mode == 2 ? s_kept : nullptr;
					void *keep = mode ? s_keep[0] : nullptr;
					double best[2] = {1e9, 1e9};
					for (int round = 0; round < 60; ++round)
						for (int which = 0; which < 2; ++which)
						{
							double t = Seconds();
							for (int i = 0; i < 40; ++i)
								if (which)
									R_SkinXSurfaceSkinned((XSurface *)&surf, s_bones, (const unsigned long long *)in,
									                      (unsigned long long *)keep, s_out[1]);
								else
									original(&surf, s_bones, in, keep, s_out[0]);
							t = (Seconds() - t) / 40 / 2000 * 1e9;
							if (t < best[which])
								best[which] = t;
						}
					static const char *const modes[] = {"normals turned", "turned and kept", "kept from before"};
					printf("%-9s %-17s original %5.1f ns a vertex, AVX2 %5.1f (%.1fx)\n", deformed ? "blended" : "rigid",
					       modes[mode], best[0], best[1], best[0] / best[1]);
				}
		}
		return 0;
	}
	int cases = 0;
	for (int i = 0; i < 8000; ++i)
	{
		XSurfaceSkin surf;
		static const float scales[] = {1, 1, 1.02f, 3, 200, 1e8f};
		int verts = i % 10 ? s_random.Below(200) : s_random.Below(MAX_VERTS);
		MakeModel(&surf, verts, i & 1, i < 6000 ? scales[i % 6] : 1);
		if (i >= 6000)
			UnitNormals(verts);
		int mode = (i / 2) % 4;  // the last: kept normals given, and nowhere to keep them
		const void *in = mode >= 2 ? s_kept : nullptr;
		for (int side = 0; side < 2; ++side)
		{
			void *keep = mode == 1 || mode == 2 ? s_keep[side] : nullptr;
			memset(s_out[side], 0xCD, sizeof(s_out[side]));
			memset(s_keep[side], 0xCD, sizeof(s_keep[side]));
			if (side)
				R_SkinXSurfaceSkinned((XSurface *)&surf, s_bones, (const unsigned long long *)in,
				                      (unsigned long long *)keep, s_out[1]);
			else
				original(&surf, s_bones, in, keep, s_out[0]);
		}
		if (memcmp(s_out[0], s_out[1], sizeof(s_out[0])) || memcmp(s_keep[0], s_keep[1], sizeof(s_keep[0])))
			return printf("FAIL AVX2: case %d, %d vertices, mode %d\n", i, verts, mode), 1;
		++cases;
	}
	printf("R_SkinXSurfaceSkinned: %d models the same as the original\n", cases);
	return 0;
}
