// R_AddAabbTreeSurfacesInFrustum_r (Store 1401D1380) beside enhanced/gfx_d3d/r_dpvs_static.cpp (P0051): the surfaces
// and static models marked, for views of made-up maps, and with "bench" how long each takes.
#include "exe.h"
#include "../../enhanced/gfx_d3d/r_dpvs_static.cpp"
#include <asm/prctl.h>
#include <cmath>
#include <sys/syscall.h>
#include <unistd.h>
#include <vector>

typedef void EXE_FN Original(const GfxAabbTree *, const DpvsClipPlanes *);

enum { SMODELS = 6000, SURFACES = 8000 };
static float s_smodels[SMODELS][9], s_surfaces[SURFACES][6];
static unsigned short s_sorted[SURFACES * 2];
static unsigned char s_vis[2][2][65536];
static Random s_random = {0x2545F4914F6CDD1Dull};
static std::vector<GfxAabbTree> s_trees;
static std::vector<unsigned short> s_indexes;

static void Box(float *box, const float *mid, const float *half)
{
	for (int i = 0; i < 3; ++i)
	{
		box[i] = mid[i] + s_random.Unit() * half[i];
		box[i + 3] = fabsf(s_random.Unit()) * (s_random.Below(4) ? 60 : 400);
	}
}

static void Fill(int at, const float *mid, const float *half, int depth)
{
	GfxAabbTree tree = {};
	memcpy(tree.mid, mid, 12);
	memcpy(tree.half, half, 12);
	if (depth)
	{
		int first = (int)s_trees.size(), count = 2 + s_random.Below(3);
		tree.childCount = (unsigned short)count;
		tree.childrenOffset = (first - at) * (int)sizeof(GfxAabbTree);
		s_trees.resize(first + count);
		for (int i = 0; i < count; ++i)
		{
			float m[3], h[3];
			for (int a = 0; a < 3; ++a)
			{
				h[a] = half[a] * (0.4f + 0.3f * fabsf(s_random.Unit()));
				m[a] = mid[a] + s_random.Unit() * (half[a] - h[a]);
			}
			Fill(first + i, m, h, depth - 1);
		}
	}
	// (a box that has children has everything in them too)
	tree.smodelIndexCount = (unsigned short)s_random.Below(12);
	tree.smodelIndexes = (const unsigned short *)s_indexes.size();
	for (int i = 0; i < tree.smodelIndexCount; ++i)
	{
		unsigned short s = (unsigned short)s_random.Below(SMODELS);
		s_indexes.push_back(s);
		Box(s_smodels[s], mid, half);
	}
	tree.surfaceCount = (unsigned short)s_random.Below(16);
	tree.startSurfIndex = (unsigned short)s_random.Below(SURFACES - 16);
	tree.surfaceCountNoDecal = (unsigned short)s_random.Below(16);
	tree.startSurfIndexNoDecal = (unsigned short)(SURFACES + s_random.Below(SURFACES - 16));
	for (int i = 0; i < tree.surfaceCount; ++i)
		Box(s_surfaces[s_sorted[tree.startSurfIndex + i]], mid, half);
	s_trees[at] = tree;
}

static void MakeMap(int depth)
{
	const float mid[3] = {100, -200, 50}, half[3] = {4000, 4000, 1000};
	for (unsigned short &s : s_sorted)
		s = (unsigned short)s_random.Below(SURFACES);
	s_trees.assign(1, {});
	s_indexes.clear();
	Fill(0, mid, half, depth);
	for (GfxAabbTree &t : s_trees)
		t.smodelIndexes = s_indexes.data() + (size_t)t.smodelIndexes;
}

static float s_planes[MAX_VIEW_PLANES][4];

static void MakeView(DpvsClipPlanes *clip, int count)
{
	float eye[3] = {s_random.Unit() * 3000, s_random.Unit() * 3000, s_random.Unit() * 200};
	float yaw = s_random.Unit() * 3.14159f;
	clip->count = count;
	for (int i = 0; i < count; ++i)
	{
		float *p = s_planes[i], side = i & 1 ? 1.0f : -1.0f, a = yaw + side * (0.7f + 0.2f * (float)(i / 4));
		if ((i & 3) < 2)  // the sides
			p[0] = -side * -sinf(a), p[1] = -side * cosf(a), p[2] = 0;
		else  // top and bottom
			p[0] = cosf(yaw) * 0.5f, p[1] = sinf(yaw) * 0.5f, p[2] = side * 0.866f;
		if (!s_random.Below(6))  // along an axis, through a corner of a box: sums of exactly nothing
		{
			int axis = s_random.Below(3);
			memset(p, 0, 12);
			p[axis] = side;
			const float *box = s_smodels[s_random.Below(SMODELS)];
			p[3] = -(p[axis] * box[axis] + box[axis + 3]);
		}
		else
			p[3] = -(p[0] * eye[0] + p[1] * eye[1] + p[2] * eye[2]);
		clip->plane[i] = p;
	}
}

int main(int argc, char **argv)
{
	LoadExe(argv[1]);
	static unsigned char *tls[4];
	alignas(16) static unsigned char block[0x100];
	static void *teb[0x20];
	unsigned int slot = 1;
	tls[slot] = block;
	teb[0x58 / 8] = tls;
	_tls_index = slot;
	syscall(SYS_arch_prctl, ARCH_SET_GS, teb);
	GfxWorldDpvsStatic world = {};
	world.sortedSurfIndex = s_sorted;
	world.smodelInsts = (const char *)s_smodels;
	world.surfacesBounds = (const char *)s_surfaces;
	data_144432638 = &world;
	alignas(16) static unsigned char dvar[sizeof(dvar_t)];
	data_14442EDB0 = (dvar_t *)dvar;
	Original *original = (Original *)0x1401D1380;
	auto run = [&](int side, const DpvsClipPlanes *clip) {
		*(void **)(block + 0x18) = s_vis[side][0];
		*(void **)(block + 0x10) = s_vis[side][1];
		if (side)
			R_AddAabbTreeSurfacesInFrustum_r(s_trees.data(), clip);
		else
			original(s_trees.data(), clip);
	};
	if (argc > 2 && !strcmp(argv[2], "bench"))
	{
		for (int count : {5, 9, 14})
		{
			MakeMap(6);
			DpvsClipPlanes views[32];
			static float planes[32][MAX_VIEW_PLANES][4];
			for (int v = 0; v < 32; ++v)
			{
				MakeView(&views[v], count);
				memcpy(planes[v], s_planes, sizeof(s_planes));
				for (int i = 0; i < count; ++i)
					views[v].plane[i] = planes[v][i];
			}
			double best[3] = {1e9, 1e9, 1e9};
			for (int round = 0; round < 40; ++round)
				for (int which = 0; which < 3; ++which)
				{
					s_hasAVX2 = which == 2;
					double total = 0;
					for (const DpvsClipPlanes &view : views)
					{
						memset(s_vis, 0, sizeof(s_vis));
						double t = Seconds();
						run(which != 0, &view);
						total += Seconds() - t;
					}
					total *= 1e6 / 32;
					if (total < best[which])
						best[which] = total;
				}
			printf("%2d planes, %zu boxes: original %6.1f us a view, SSE2 %6.1f, AVX2 %6.1f (%.1fx)\n", count, s_trees.size(), best[0],
			       best[1], best[2], best[0] / best[2]);
		}
		return 0;
	}
	int cases = 0;
	long marked = 0;
	for (int paths = 0; paths < 1 + (int)Enhanced_CpuHasAVX2(); ++paths)
		for (int i = 0; i < 6000; ++i)
		{
			s_hasAVX2 = paths;
			if (i % 20 == 0)
				MakeMap(i / 20 % 6);
			DpvsClipPlanes clip;
			MakeView(&clip, i % (MAX_VIEW_PLANES + 1));
			data_14442EDB0->current.enabled = s_random.Below(2);
			for (int k = 0; k < 2; ++k)  // some marked by an earlier walk
				for (unsigned char &v : s_vis[0][k])
					v = i % 3 == 0 && !s_random.Below(5);
			memcpy(s_vis[1], s_vis[0], sizeof(s_vis[0]));
			run(0, &clip);
			run(1, &clip);
			if (memcmp(s_vis[0], s_vis[1], sizeof(s_vis[0])))
				return printf("FAIL %s: case %d, %u planes\n", paths ? "AVX2" : "SSE2", i, clip.count), 1;
			for (unsigned char v : s_vis[0][0])
				marked += v;
			++cases;
		}
	printf("R_AddAabbTreeSurfacesInFrustum_r: %d views the same as the original (%ld models seen)\n", cases, marked);
	return 0;
}
