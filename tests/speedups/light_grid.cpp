// The Store's model lighting (1401B3210, 1401B2A70, 1401B4C00, 1401F0990) beside enhanced/gfx_d3d/r_light_grid.cpp
// (P0057): the colours and texels, and with "bench" how long each takes. What they call is the exe's on both sides.
#include "exe.h"
#include "../../enhanced/gfx_d3d/r_light_grid.cpp"
#include <cmath>

void R_ApplyLightGridTweaksToLightGridColors(unsigned short *channels) { ((void EXE_FN (*)(void *))0x1401B2720)(channels); }
void R_AddHeroOnlyLightsToGridColors(unsigned short *channels, const float *origin, const float *a, const float *b)
{
	((void EXE_FN (*)(void *, const void *, const void *, const void *))0x1401F1140)(channels, origin, a, b);
}

typedef void EXE_FN Blend(const void *, const void *, const void *, unsigned int, void *, const void *, const void *, const void *);
typedef void EXE_FN One(const void *, int, void *, const void **, const void *, const void *, const void *);
typedef void EXE_FN Texels(const void *, unsigned char, void *);
typedef void EXE_FN Gather(const void *, const void *, void *);

static Random s_random = {0xD1342543DE82EF95ull};
static GfxLightGridColors s_colors[64];
static dvar_t s_dvars[3];
alignas(16) static unsigned char s_texels[2][8192];

static void Vector(float *v, float scale)
{
	for (int i = 0; i < 3; ++i)
		v[i] = s_random.Unit() * scale;
}

int main(int argc, char **argv)
{
	LoadExe(argv[1]);
	Blend *blend = (Blend *)0x1401B3210;
	One *one = (One *)0x1401B2A70;
	Texels *write = (Texels *)0x1401B4C00;
	Gather *gather = (Gather *)0x1401F0990;
	((void EXE_FN (*)())0x1401F0E60)();  // GenerateLightGridBasisDirs
	bool bench = argc > 2 && !strcmp(argv[2], "bench");
	// the world's lights for characters: 0x44 bytes each
	static unsigned char world[0x400], lights[4][0x44];
	*(void **)0x144431BB0 = world;
	*(int *)(world + 0x3B4) = 4;
	*(void **)(world + 0x3B8) = lights;
	data_14442ED08 = &s_dvars[0];
	data_14442ECE8 = &s_dvars[1];
	data_14442ECF0 = &s_dvars[2];
	data_1441904C8 = 256;
	data_1441904CC = 384;
	for (auto &c : s_colors)
		for (auto &rgb : c.rgb)
			for (unsigned char &v : rgb)
				v = (unsigned char)s_random.Next();
	GfxLightGrid grid = {};
	grid.colorCount = 64;
	grid.colors = s_colors;
	auto makeLights = [&] {
		for (auto &l : lights)
		{
			l[0] = s_random.Below(3) ? 2 : 3;  // a spotlight, or all round
			Vector((float *)(l + 4), 1);
			for (int i = 0; i < 3; ++i)
				((float *)(l + 4))[i] = fabsf(((float *)(l + 4))[i]);
			float *dir = (float *)(l + 0x10);
			Vector(dir, 1);
			float len = sqrtf(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]) + 1e-9f;
			for (int i = 0; i < 3; ++i)
				dir[i] /= len;
			Vector((float *)(l + 0x28), 300);
			*(float *)(l + 0x34) = 500;
			*(float *)(l + 0x38) = -0.5f;
			*(float *)(l + 0x3C) = 0.5f;
			*(int *)(l + 0x40) = (int)s_random.Below(12);
		}
	};
	if (bench)
	{
		unsigned short index[8], weight[8];
		for (int i = 0; i < 8; ++i)
			index[i] = (unsigned short)s_random.Below(64), weight[i] = 32;
		GfxLightGridColors out;
		float color[3] = {0.5f, 0.4f, 0.3f}, dir[3] = {0.3f, 0.5f, 0.81f};
		alignas(16) static float energy[56][3];
		double best[3][3];
		for (auto &b : best)
			for (double &v : b)
				v = 1e9;
		for (int round = 0; round < 300; ++round)
			for (int which = 0; which < 3; ++which)
				for (int kind = 0; kind < 3; ++kind)
				{
					s_hasAVX2 = which == 2;
					double t = Seconds();
					for (int i = 0; i < 500; ++i)
						if (kind == 0)
							which ? R_FixedPointBlendLightGridColors(&grid, index, weight, 8, &out, nullptr, nullptr, nullptr)
							      : blend(&grid, index, weight, 8, &out, nullptr, nullptr, nullptr);
						else if (kind == 1)
							which ? R_SetLightGridColors(&s_colors[i & 63], 7, s_texels[0]) : write(&s_colors[i & 63], 7, s_texels[0]);
						else
							which ? GatherIncidentEnergyInSpaceForLightFromDir(color, dir, energy) : gather(color, dir, energy);
					t = (Seconds() - t) / 500 * 1e9;
					if (t < best[kind][which])
						best[kind][which] = t;
				}
		const char *const names[] = {"eight corners mixed", "written to the texture", "a light added"};
		for (int kind = 0; kind < 3; ++kind)
			printf("%-23s original %6.1f ns a model, SSE2 %6.1f, AVX2 %6.1f (%.1fx)\n", names[kind], best[kind][0], best[kind][1],
			       best[kind][2], best[kind][0] / best[kind][2]);
		return 0;
	}
	int cases = 0;
	for (int paths = 0; paths < 1 + (int)Enhanced_CpuHasAVX2(); ++paths)
		for (int i = 0; i < 20000; ++i, ++cases)
		{
			s_hasAVX2 = paths;
			for (dvar_t &d : s_dvars)
				d.current.enabled = s_random.Below(2);
			static dvar_t tweaks[2];  // the tweaks' intensity and contrast (1401B2720)
			for (int k = 0; k < 2; ++k)
			{
				tweaks[k].current.value = s_random.Unit() + 1;
				*(dvar_t **)(0x14442ECF8 + k * 8) = &tweaks[k];
			}
			makeLights();
			unsigned short index[8], weight[8];
			int left = 256;
			for (int k = 0; k < 8; ++k)
			{
				index[k] = (unsigned short)s_random.Below(64);
				weight[k] = (unsigned short)(i % 5 == 4 ? s_random.Below(65536) : k == 7 ? left : s_random.Below(left + 1));
				left -= weight[k];
			}
			float origin[3], a[3], b[3];
			Vector(origin, 300), Vector(a, 1), Vector(b, 1);
			const float *po = s_random.Below(2) ? origin : nullptr, *pa = s_random.Below(3) ? nullptr : a, *pb = s_random.Below(3) ? nullptr : b;
			unsigned count = s_random.Below(9);
			GfxLightGridColors out[2];
			memset(out, 0xCD, sizeof(out));
			blend(&grid, index, weight, count, &out[0], po, pa, pb);
			R_FixedPointBlendLightGridColors(&grid, index, weight, count, &out[1], po, pa, pb);
			if (memcmp(&out[0], &out[1], sizeof(out[0])))
				return printf("FAIL R_FixedPointBlendLightGridColors, case %d\n", i), 1;
			const void *from0 = &s_colors[index[0]];
			const GfxLightGridColors *from1 = &s_colors[index[0]];
			int colorsIndex = s_random.Below(4) ? index[0] : 63;
			memset(out, 0xCD, sizeof(out));
			one(&grid, colorsIndex, &out[0], &from0, po, pa, pb);
			sub_1401B2A70(&grid, colorsIndex, &out[1], &from1, po, pa, pb);
			if (memcmp(&out[0], &out[1], sizeof(out[0])) || (from0 == &out[0]) != (from1 == &out[1]))
				return printf("FAIL sub_1401B2A70, case %d\n", i), 1;
			memset(s_texels, 0xCD, sizeof(s_texels));
			write(&s_colors[index[1]], (unsigned char)i, s_texels[0]);
			R_SetLightGridColors(&s_colors[index[1]], (unsigned char)i, s_texels[1]);
			if (memcmp(s_texels[0], s_texels[1], sizeof(s_texels[0])))
				return printf("FAIL R_SetLightGridColors, case %d\n", i), 1;
			static float energy[2][57][3];
			for (auto &e : energy[0])
				Vector(e, 2);
			memcpy(energy[1], energy[0], sizeof(energy[0]));
			gather(a, b, energy[0]);
			GatherIncidentEnergyInSpaceForLightFromDir(a, b, energy[1]);
			if (memcmp(energy[0], energy[1], sizeof(energy[0])))
				return printf("FAIL GatherIncidentEnergyInSpaceForLightFromDir, case %d\n", i), 1;
		}
	printf("model lighting: %d cases of 4 functions the same as the original\n", cases);
	return 0;
}
