// enhanced/gfx_d3d/r_dpvs_static.cpp: what of the map a view can see, faster (P0056; B0068).
//
// R_AddAabbTreeSurfacesInFrustum_r (Store 1401D1380) walks the tree of boxes the map's surfaces and static models are
// in, and tests each box with one plane of the view at a time. Here the planes are laid out once for the whole walk,
// and a box is tested with eight of them at a time with AVX2. The sums are the original's, in its
// order, so exactly the same surfaces and models are marked.
#include "enhanced/cpu.h"
#include "qcommon/dvar.h"

struct GfxAabbTree
{
	float mid[3];
	float half[3];
	unsigned short childCount;
	unsigned short surfaceCountNoDecal;
	unsigned short startSurfIndexNoDecal;
	unsigned short surfaceCount;
	unsigned short startSurfIndex;
	unsigned short smodelIndexCount;
	char unknown24[0x28 - 0x24];
	const unsigned short *smodelIndexes;
	int childrenOffset;
	int unknown34;
};
static_assert(sizeof(GfxAabbTree) == 0x38, "GfxAabbTree (Store)");
static_assert(__builtin_offsetof(GfxAabbTree, smodelIndexes) == 0x28, "GfxAabbTree::smodelIndexes (Store)");

enum { MAX_VIEW_PLANES = 16 };

struct DpvsClipPlanes
{
	const float *plane[MAX_VIEW_PLANES];
	unsigned int count;
};

// rgp.world's part for this, as far as it is read here
struct GfxWorldDpvsStatic
{
	char unknown0[0x68];
	const unsigned short *sortedSurfIndex;  // 68
	const char *smodelInsts;                // 70: 0x24 bytes each, from their bounds (mid, half)
	char unknown78[0x80 - 0x78];
	const char *surfacesBounds;             // 80: 0x18 bytes each
};

extern const GfxWorldDpvsStatic *data_144432638;
extern dvar_t *data_14442EDB0;  // set: without decals
extern "C" unsigned int _tls_index;

struct CullView
{
	unsigned char *smodelVis;
	unsigned char *surfaceVis;
	const GfxWorldDpvsStatic *world;
	const unsigned short *sortedSurfIndex;
	bool noDecals;
};

static void R_MarkAll(const GfxAabbTree *tree, const CullView *view)
{
	for (unsigned int i = 0; i < tree->smodelIndexCount; ++i)
		view->smodelVis[tree->smodelIndexes[i]] = 1;
	const unsigned short *surfs = view->sortedSurfIndex + (view->noDecals ? tree->startSurfIndexNoDecal : tree->startSurfIndex);
	for (unsigned int i = view->noDecals ? tree->surfaceCountNoDecal : tree->surfaceCount; i; --i)
		view->surfaceVis[*surfs++] = 1;
}

typedef float Lanes8 __attribute__((vector_size(32)));
#define MASK8(m) ((unsigned int)_mm256_movemask_ps((__m256)(m)))

struct Planes8
{
	struct Group
	{
		Lanes8 normal[3], size[3], dist; /* size: the normal without its signs */
	} group[MAX_VIEW_PLANES / 8];
};

/* The planes of `active` (a bit each) that have the box behind them: none, and it can be seen */
__attribute__((target("avx2"))) static inline __attribute__((always_inline)) bool R_CullBox8(
    const Planes8 *planes, unsigned int active, const float *box)
{
	const Planes8::Group *p = planes->group;
	for (; active; active >>= 8, ++p)
	{
		Lanes8 d = p->size[0] * box[3] + (p->normal[0] * box[0] + p->dist);
		d = d + p->normal[1] * box[1] + p->size[1] * box[4] + p->normal[2] * box[2] + p->size[2] * box[5];
		if (MASK8(d <= Lanes8{}) & active)
			return true;
	}
	return false;
}

__attribute__((target("avx2"))) static void R_AddTree8(const GfxAabbTree *tree, const Planes8 *planes, unsigned int active,
                                                       const CullView *view)
{
	unsigned int crossing = 0; /* the planes the box is on both sides of: the others say nothing about its inside */
	const Planes8::Group *p = planes->group;
	for (unsigned int shift = 0, left = active; left; left >>= 8, shift += 8, ++p)
	{
		Lanes8 d = p->normal[0] * tree->mid[0] + p->dist, h0 = p->size[0] * tree->half[0];
		Lanes8 d1 = p->normal[1] * tree->mid[1], h1 = p->size[1] * tree->half[1];
		Lanes8 d2 = p->normal[2] * tree->mid[2], h2 = p->size[2] * tree->half[2];
		if (MASK8(d + h0 + d1 + h1 + d2 + h2 <= Lanes8{}) & left)
			return;
		crossing |= (left & ~MASK8(d - h0 + d1 - h1 + d2 - h2 >= Lanes8{}) & ((1u << 8) - 1)) << shift;
	}
	if (!crossing)
		return R_MarkAll(tree, view);
	if (tree->childCount)
	{
		const GfxAabbTree *child = (const GfxAabbTree *)((const char *)tree + tree->childrenOffset);
		for (unsigned int i = tree->childCount; i; --i)
			R_AddTree8(child++, planes, crossing, view);
		return;
	}
	for (unsigned int i = 0; i < tree->smodelIndexCount; ++i)
	{
		unsigned int smodel = tree->smodelIndexes[i];
		if (!view->smodelVis[smodel] &&
		    !R_CullBox8(planes, crossing, (const float *)(view->world->smodelInsts + smodel * 0x24ull)))
			view->smodelVis[smodel] = 1;
	}
	const unsigned short *surfs =
	    view->sortedSurfIndex + (view->noDecals ? tree->startSurfIndexNoDecal : tree->startSurfIndex);
	for (unsigned int i = view->noDecals ? tree->surfaceCountNoDecal : tree->surfaceCount; i; --i)
	{
		unsigned int surf = *surfs++;
		if (!view->surfaceVis[surf] &&
		    !R_CullBox8(planes, crossing, (const float *)(view->world->surfacesBounds + surf * 0x18ull)))
			view->surfaceVis[surf] = 1;
	}
}

__attribute__((target("avx2"))) static __attribute__((noinline)) void R_AddTrees8(const GfxAabbTree *tree, const DpvsClipPlanes *clip,
                                                                                  const CullView *view)
{
	alignas(32) float rows[7][MAX_VIEW_PLANES] = {};
	for (unsigned int i = 0; i < clip->count; ++i)
	{
		const float *plane = clip->plane[i];
		for (int axis = 0; axis < 3; ++axis)
		{
			rows[axis][i] = plane[axis];
			rows[axis + 3][i] = __builtin_fabsf(plane[axis]);
		}
		rows[6][i] = plane[3];
	}
	Planes8 planes;
	for (int g = 0; g < MAX_VIEW_PLANES / 8; ++g)
	{
		for (int axis = 0; axis < 3; ++axis)
		{
			planes.group[g].normal[axis] = *(const Lanes8 *)&rows[axis][g * 8];
			planes.group[g].size[axis] = *(const Lanes8 *)&rows[axis + 3][g * 8];
		}
		planes.group[g].dist = *(const Lanes8 *)&rows[6][g * 8];
	}
	R_AddTree8(tree, &planes, (1u << clip->count) - 1, view);
}

// Store 1401D1380  gfx_d3d/r_dpvs_static.cpp (R_AddAabbTreeSurfacesInFrustum_r)
void R_AddAabbTreeSurfacesInFrustum_r(const GfxAabbTree *tree, const DpvsClipPlanes *clipPlanes)
{
	unsigned char **tlsArray;
	__asm__ volatile("movq %%gs:0x58, %0" : "=r"(tlsArray));
	unsigned char *tls = tlsArray[_tls_index];
	CullView view;
	view.smodelVis = *(unsigned char **)(tls + 0x18);
	view.surfaceVis = *(unsigned char **)(tls + 0x10);
	view.world = data_144432638;
	view.sortedSurfIndex = view.world->sortedSurfIndex;
	view.noDecals = data_14442EDB0->current.enabled;
	R_AddTrees8(tree, clipPlanes, &view);
}
