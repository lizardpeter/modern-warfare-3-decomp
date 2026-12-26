// enhanced/gfx_d3d/r_model_skin.cpp: moving a model's vertices with its bones, faster (P0055; B0067).
//
// R_SkinXSurfaceSkinned (Store 1401EF0B0) picks one of fourteen loops: vertices on one to four bones, whole models or
// parts of them on one bone, each with the normals turned, turned and kept for the other views of the frame, or taken
// from there. The Store's loops are SSE, but turn a normal through two helpers that move it a byte at a time through
// the stack (1401F06B0, 1401F0600), and read each weight the same way. Here the whole function is replaced: the same
// arithmetic in the same order, so every byte written is the same, without the trips through the stack, and with AVX2
// (a normal and its tangent at once, two bones at once).
#include "enhanced/cpu.h"
#include "gfx_d3d/r_xsurface.h"

struct GfxPackedVertex
{
	float xyz[3];
	float binormalSign;
	unsigned long long colorTexCoord;
	unsigned long long normalTangent;
};
static_assert(sizeof(GfxPackedVertex) == 0x20, "GfxPackedVertex");

// The part of XSurface skinning reads (0x18 to 0x40)
struct XSurfaceSkin
{
	char unknown0;
	bool deformed;  // bit 0x40: vertices on up to four bones; else runs of vertices, each on one
	unsigned short vertCount;
	char unknown4[0x18 - 4];
	short blendCount[4];  // vertices on one, two, three and four bones
	const unsigned short *vertsBlend;  // bones as offsets into the matrices, and weights of all but the first bone
	const GfxPackedVertex *verts0;
	unsigned int vertListCount;
	const struct XRigidVertList *vertList;
};
static_assert(__builtin_offsetof(XSurfaceSkin, vertsBlend) == 0x20, "XSurface::vertsBlend");
static_assert(__builtin_offsetof(XSurfaceSkin, vertList) == 0x38, "XSurface::vertList");

struct XRigidVertList
{
	unsigned short boneOffset;
	unsigned short vertCount;
	char unknown4[0x10 - 4];
};
static_assert(sizeof(XRigidVertList) == 0x10, "XRigidVertList");

enum NormalMode
{
	NORMALS_TURN,  // turned
	NORMALS_KEEP,  // turned, and kept in the frame's cache
	NORMALS_KEPT,  // the frame before turned them the same way: copied from its cache, and into this one's
};

#define AVX2 __attribute__((target("avx2")))
#define INLINE static inline __attribute__((always_inline))

// The original adds a sign-extended low component to its neighbour shifted left 32.
// A negative low component borrows one, including wraparound at INT_MIN. Both byte
// packing stages together clamp each resulting unsigned dword to 255. In particular
// negative components become 255, which signed saturating packs alone would lose.
AVX2 INLINE unsigned long long R_PackNormals(__m256i components)
{
	__m256i borrow = _mm256_slli_epi64(_mm256_srai_epi32(components, 31), 32);
	__m256i bytes = _mm256_min_epu32(_mm256_add_epi32(components, borrow), _mm256_set1_epi32(255));
	__m128i words = _mm_packs_epi32(_mm256_castsi256_si128(bytes), _mm256_extracti128_si256(bytes, 1));
	return (unsigned long long)_mm_cvtsi128_si64(_mm_packus_epi16(words, words));
}

INLINE __m128 R_Weight(unsigned short weight)
{
	return _mm_set1_ps((float)weight * (1.0f / 65536.0f));
}

struct SkinAVX2
{
	// The same vertex moved by two bones: the first in the low half
	AVX2 INLINE __m256 Rows(const float *a, const float *b)
	{
		return _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_loadu_ps(a)), _mm_loadu_ps(b), 1);
	}

	// Either two bone transforms of the same vertex or two vertices of a rigid run.
	AVX2 INLINE __m256 Positions(const float *a, const float *b, __m256 vv)
	{
		__m256 x = _mm256_mul_ps(_mm256_permute_ps(vv, 0x00), Rows(a, b));
		__m256 y = _mm256_mul_ps(_mm256_permute_ps(vv, 0x55), Rows(a + 4, b + 4));
		__m256 z = _mm256_mul_ps(_mm256_permute_ps(vv, 0xAA), Rows(a + 8, b + 8));
		return _mm256_blend_ps(_mm256_add_ps(_mm256_add_ps(y, x), _mm256_add_ps(z, Rows(a + 12, b + 12))), vv, 0x88);
	}

	AVX2 INLINE __m128 Position(const float *m, __m128 v)
	{
		__m128 x = _mm_mul_ps(_mm_permute_ps(v, 0x00), _mm_loadu_ps(m));
		__m128 y = _mm_mul_ps(_mm_permute_ps(v, 0x55), _mm_loadu_ps(m + 4));
		__m128 z = _mm_mul_ps(_mm_permute_ps(v, 0xAA), _mm_loadu_ps(m + 8));
		return _mm_blend_ps(_mm_add_ps(_mm_add_ps(y, x), _mm_add_ps(z, _mm_loadu_ps(m + 12))), v, 8);
	}

	AVX2 INLINE unsigned long long Normals(unsigned long long packed, const float *m)
	{
		__m256 scale = _mm256_setr_ps(127.0f, 127.0f, 127.0f, 255.0f, 127.0f, 127.0f, 127.0f, 255.0f);
		__m256 offset = _mm256_setr_ps(127.0f, 127.0f, 127.0f, -192.0f, 127.0f, 127.0f, 127.0f, -192.0f);
		__m256 n = _mm256_cvtepi32_ps(_mm256_cvtepu8_epi32(_mm_cvtsi64_si128((long long)packed)));
		n = _mm256_div_ps(_mm256_sub_ps(n, offset), scale);
		n = _mm256_mul_ps(_mm256_permute_ps(n, 0xFF), n);
		__m256 x = _mm256_mul_ps(_mm256_permute_ps(n, 0x00), _mm256_broadcast_ps((const __m128 *)m));
		__m256 y = _mm256_mul_ps(_mm256_permute_ps(n, 0x55), _mm256_broadcast_ps((const __m128 *)(m + 4)));
		__m256 z = _mm256_mul_ps(_mm256_permute_ps(n, 0xAA), _mm256_broadcast_ps((const __m128 *)(m + 8)));
		n = _mm256_blend_ps(_mm256_add_ps(_mm256_add_ps(y, x), z), _mm256_broadcast_ps((const __m128 *)(m + 12)), 0x88);
		__m256i i = _mm256_cvttps_epi32(_mm256_add_ps(_mm256_mul_ps(n, scale), offset));
		return R_PackNormals(i);
	}

	template <int BONES>
	AVX2 INLINE __m128 Blend(const char *bones, const unsigned short *blend, __m128 v)
	{
		const float *m0 = (const float *)(bones + blend[0]);
		if constexpr (BONES == 1)
			return Position(m0, v);
		else
		{
			__m256 p01 = Positions(m0, (const float *)(bones + blend[1]), _mm256_set_m128(v, v));
			__m128 p0 = _mm256_castps256_ps128(p01), p1 = _mm256_extractf128_ps(p01, 1), w1 = R_Weight(blend[2]);
			if constexpr (BONES == 2)
				return _mm_add_ps(_mm_mul_ps(_mm_sub_ps(p1, p0), w1), p0);
			__m128 w2 = R_Weight(blend[4]);
			__m128 w0 = _mm_sub_ps(_mm_sub_ps(_mm_set1_ps(1.0f), w1), w2);
			__m128 sum = _mm_mul_ps(p1, w1);
			if constexpr (BONES == 3)
				sum = _mm_add_ps(_mm_mul_ps(Position((const float *)(bones + blend[3]), v), w2), sum);
			if constexpr (BONES == 4)
			{
				__m256 p23 = Positions((const float *)(bones + blend[3]), (const float *)(bones + blend[5]), _mm256_set_m128(v, v));
				__m128 w3 = R_Weight(blend[6]);
				w0 = _mm_sub_ps(w0, w3);
				sum = _mm_add_ps(_mm_mul_ps(_mm256_castps256_ps128(p23), w2), sum);
				sum = _mm_add_ps(_mm_mul_ps(_mm256_extractf128_ps(p23, 1), w3), sum);
			}
			return _mm_add_ps(sum, _mm_mul_ps(p0, w0));
		}
	}
};

// ---- the loops, once for each

struct SkinArrays
{
	const GfxPackedVertex *in;
	GfxPackedVertex *out;  // the frame's vertex buffer: write-combined, 16-byte aligned
	const unsigned long long *normalsIn;
	unsigned long long *normalsOut;
};

template <NormalMode MODE, int BONES>
AVX2 INLINE void R_SkinVertex(const char *bones, const unsigned short *blend, SkinArrays *a)
{
	__m128 position = SkinAVX2::Blend<BONES>(bones, blend, _mm_loadu_ps(a->in->xyz));
	unsigned long long normals;
	if constexpr (MODE == NORMALS_KEPT)
		normals = *a->normalsIn++;
	else
		normals = SkinAVX2::Normals(a->in->normalTangent, (const float *)(bones + blend[0]));
	if constexpr (MODE != NORMALS_TURN)
		*a->normalsOut++ = normals;
	_mm_stream_ps(a->out->xyz, position);
	_mm_stream_si128((__m128i *)&a->out->colorTexCoord,
	                 _mm_set_epi64x((long long)normals, (long long)a->in->colorTexCoord));
	++a->in;
	++a->out;
}

template <NormalMode MODE, int BONES>
AVX2 INLINE const unsigned short *R_SkinRun(const char *bones, const unsigned short *blend, int count,
                                            SkinArrays *arrays)
{
	SkinArrays a = *arrays;
	for (; count > 0; --count, blend += BONES * 2 - 1)
		R_SkinVertex<MODE, BONES>(bones, blend, &a);
	*arrays = a;
	return blend;
}

template <NormalMode MODE>
AVX2 static __attribute__((noinline)) void R_SkinSurface(const XSurfaceSkin *surf, const char *bones,
                                                         SkinArrays arrays)
{
	if (*(const unsigned char *)&surf->deformed & 0x40)
	{
		const unsigned short *blend = surf->vertsBlend;
		blend = R_SkinRun<MODE, 1>(bones, blend, surf->blendCount[0], &arrays);
		blend = R_SkinRun<MODE, 2>(bones, blend, surf->blendCount[1], &arrays);
		blend = R_SkinRun<MODE, 3>(bones, blend, surf->blendCount[2], &arrays);
		R_SkinRun<MODE, 4>(bones, blend, surf->blendCount[3], &arrays);
		return;
	}
	const XRigidVertList *list = surf->vertList;
	for (unsigned int i = 0; i < surf->vertListCount; ++i, ++list)
	{
		unsigned int vert = list->vertCount;
		if constexpr (MODE == NORMALS_KEPT)
		{
			// One matrix for the run, two vertices per iteration. The output
			// buffer guarantees only 16-byte alignment, even for a pair.
			for (; vert >= 2; vert -= 2)
			{
				const float *m = (const float *)(bones + list->boneOffset);
				__m256 pos = SkinAVX2::Positions(m, m, SkinAVX2::Rows(arrays.in[0].xyz, arrays.in[1].xyz));
				__m128i normals = _mm_loadu_si128((const __m128i *)arrays.normalsIn);
				__m128i first = _mm_loadl_epi64((const __m128i *)&arrays.in[0].colorTexCoord);
				__m128i second = _mm_loadl_epi64((const __m128i *)&arrays.in[1].colorTexCoord);
				_mm_storeu_si128((__m128i *)arrays.normalsOut, normals);
				_mm_stream_ps(arrays.out[0].xyz, _mm256_castps256_ps128(pos));
				_mm_stream_si128((__m128i *)&arrays.out[0].colorTexCoord, _mm_unpacklo_epi64(first, normals));
				_mm_stream_ps(arrays.out[1].xyz, _mm256_extractf128_ps(pos, 1));
				_mm_stream_si128((__m128i *)&arrays.out[1].colorTexCoord, _mm_blend_epi32(second, normals, 12));
				arrays.normalsIn += 2;
				arrays.normalsOut += 2;
				arrays.in += 2;
				arrays.out += 2;
			}
		}
		for (; vert; --vert)
			R_SkinVertex<MODE, 1>(bones, &list->boneOffset, &arrays);
	}
}

// Store 1401EF0B0  gfx_d3d/r_model_skin.cpp (R_SkinXSurfaceSkinned, r_model_skin.cpp:3479)
void R_SkinXSurfaceSkinned(const XSurface *xsurf, const void *boneMatrix, const unsigned long long *normalsIn,
                           unsigned long long *normalsOut, void *vertsOut)
{
	const XSurfaceSkin *surf = (const XSurfaceSkin *)xsurf;
	SkinArrays a = {surf->verts0, (GfxPackedVertex *)vertsOut, normalsIn, normalsOut};
	const char *bones = (const char *)boneMatrix;
	if (!normalsOut)
		R_SkinSurface<NORMALS_TURN>(surf, bones, a);
	else if (!normalsIn)
		R_SkinSurface<NORMALS_KEEP>(surf, bones, a);
	else
		R_SkinSurface<NORMALS_KEPT>(surf, bones, a);
}
