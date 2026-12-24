// enhanced/gfx_d3d/r_model_skin.cpp: moving a model's vertices with its bones, faster (P0050; B0058).
//
// R_SkinXSurfaceSkinned (Store 1401EF0B0) picks one of fourteen loops: vertices on one to four bones, whole models or
// parts of them on one bone, each with the normals turned, turned and kept for the other views of the frame, or taken
// from there. The Store's loops are SSE, but turn a normal through two helpers that move it a byte at a time through
// the stack (1401F06B0, 1401F0600), and read each weight the same way. Here the whole function is replaced: the same
// arithmetic in the same order, so every byte written is the same, without the trips through the stack, and with AVX2
// where the processor has it (a normal and its tangent at once, two bones at once).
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

// 1401F0600: eight 16-bit numbers to bytes, those over 255 (negative ones among them) as 255
static unsigned long long R_PackBytes(unsigned long long low, unsigned long long high)
{
	unsigned long long out = 0;
	for (int i = 0; i < 4; ++i)
	{
		unsigned long long a = (low >> (i * 16)) & 0xFFFF, b = (high >> (i * 16)) & 0xFFFF;
		out |= (a > 0xFF ? 0xFF : a) << (i * 8);
		out |= (b > 0xFF ? 0xFF : b) << (i * 8 + 32);
	}
	return out;
}

// A turned normal out of a byte's range (a scaled bone): what the Store's packing makes of it, a borrow of a negative
// number from its neighbour included.
static __attribute__((noinline)) unsigned long long R_PackNormalsOutOfRange(const int *n)
{
	unsigned long long packed[2];
	for (int i = 0; i < 2; ++i, n += 4)
		packed[i] = R_PackBytes(((unsigned long long)n[1] << 32) + (unsigned long long)(long long)n[0],
		                        ((unsigned long long)n[3] << 32) + (unsigned long long)(long long)n[2]);
	return R_PackBytes(packed[0], packed[1]);
}

INLINE __m128 R_NormalScale() { return _mm_setr_ps(127.0f, 127.0f, 127.0f, 255.0f); }
INLINE __m128 R_NormalOffset() { return _mm_setr_ps(127.0f, 127.0f, 127.0f, -192.0f); }

// [a0 a1 a2 b3]
INLINE __m128 R_KeepW(__m128 a, __m128 b)
{
	return _mm_shuffle_ps(a, _mm_unpackhi_ps(a, b), _MM_SHUFFLE(3, 0, 1, 0));
}

INLINE __m128 R_Weight(unsigned short weight)
{
	return _mm_set1_ps((float)weight * (1.0f / 65536.0f));
}

// ---- SSE2

struct SkinSSE2
{
	INLINE __m128 Position(const float *m, __m128 v)
	{
		__m128 x = _mm_mul_ps(_mm_shuffle_ps(v, v, 0x00), _mm_loadu_ps(m));
		__m128 y = _mm_mul_ps(_mm_shuffle_ps(v, v, 0x55), _mm_loadu_ps(m + 4));
		__m128 z = _mm_mul_ps(_mm_shuffle_ps(v, v, 0xAA), _mm_loadu_ps(m + 8));
		return R_KeepW(_mm_add_ps(_mm_add_ps(y, x), _mm_add_ps(z, _mm_loadu_ps(m + 12))), v);
	}

	INLINE __m128i Normal(__m128i bytes, const float *m)
	{
		__m128 n = _mm_div_ps(_mm_sub_ps(_mm_cvtepi32_ps(bytes), R_NormalOffset()), R_NormalScale());
		n = _mm_mul_ps(_mm_shuffle_ps(n, n, 0xFF), n);
		__m128 x = _mm_mul_ps(_mm_shuffle_ps(n, n, 0x00), _mm_loadu_ps(m));
		__m128 y = _mm_mul_ps(_mm_shuffle_ps(n, n, 0x55), _mm_loadu_ps(m + 4));
		__m128 z = _mm_mul_ps(_mm_shuffle_ps(n, n, 0xAA), _mm_loadu_ps(m + 8));
		n = R_KeepW(_mm_add_ps(_mm_add_ps(y, x), z), _mm_loadu_ps(m + 12));
		return _mm_cvttps_epi32(_mm_add_ps(_mm_mul_ps(n, R_NormalScale()), R_NormalOffset()));
	}

	INLINE unsigned long long Normals(unsigned long long packed, const float *m)
	{
		__m128i zero = _mm_setzero_si128();
		__m128i words = _mm_unpacklo_epi8(_mm_cvtsi64_si128((long long)packed), zero);
		__m128i normal = Normal(_mm_unpacklo_epi16(words, zero), m), tangent = Normal(_mm_unpackhi_epi16(words, zero), m);
		__m128i over = _mm_andnot_si128(_mm_set1_epi32(0xFF), _mm_or_si128(normal, tangent));
		if (__builtin_expect(_mm_movemask_epi8(_mm_cmpeq_epi8(over, zero)) != 0xFFFF, 0))
		{
			int n[8];
			_mm_storeu_si128((__m128i *)n, normal);
			_mm_storeu_si128((__m128i *)(n + 4), tangent);
			return R_PackNormalsOutOfRange(n);
		}
		__m128i w = _mm_packs_epi32(normal, tangent);
		return (unsigned long long)_mm_cvtsi128_si64(_mm_packus_epi16(w, w));
	}

	template <int BONES>
	INLINE __m128 Blend(const char *bones, const unsigned short *blend, __m128 v)
	{
		__m128 p0 = Position((const float *)(bones + blend[0]), v);
		if constexpr (BONES == 1)
			return p0;
		else if constexpr (BONES == 2)
		{
			__m128 p1 = Position((const float *)(bones + blend[1]), v);
			return _mm_add_ps(_mm_mul_ps(_mm_sub_ps(p1, p0), R_Weight(blend[2])), p0);
		}
		else
		{
			__m128 w1 = R_Weight(blend[2]), w2 = R_Weight(blend[4]);
			__m128 w0 = _mm_sub_ps(_mm_sub_ps(_mm_set1_ps(1.0f), w1), w2);
			__m128 sum = _mm_add_ps(_mm_mul_ps(Position((const float *)(bones + blend[3]), v), w2),
			                        _mm_mul_ps(Position((const float *)(bones + blend[1]), v), w1));
			if constexpr (BONES == 4)
			{
				__m128 w3 = R_Weight(blend[6]);
				w0 = _mm_sub_ps(w0, w3);
				sum = _mm_add_ps(_mm_mul_ps(Position((const float *)(bones + blend[5]), v), w3), sum);
			}
			return _mm_add_ps(sum, _mm_mul_ps(p0, w0));
		}
	}
};

// ---- AVX2

struct SkinAVX2
{
	// The same vertex moved by two bones: the first in the low half
	AVX2 INLINE __m256 Rows(const float *a, const float *b)
	{
		return _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_loadu_ps(a)), _mm_loadu_ps(b), 1);
	}

	AVX2 INLINE __m256 Positions(const float *a, const float *b, __m128 v)
	{
		__m256 vv = _mm256_set_m128(v, v);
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
		if (__builtin_expect(!_mm256_testz_si256(i, _mm256_set1_epi32(~0xFF)), 0))
		{
			int out[8];
			_mm256_storeu_si256((__m256i *)out, i);
			return R_PackNormalsOutOfRange(out);
		}
		__m128i w = _mm_packs_epi32(_mm256_castsi256_si128(i), _mm256_extracti128_si256(i, 1));
		return (unsigned long long)_mm_cvtsi128_si64(_mm_packus_epi16(w, w));
	}

	template <int BONES>
	AVX2 INLINE __m128 Blend(const char *bones, const unsigned short *blend, __m128 v)
	{
		const float *m0 = (const float *)(bones + blend[0]);
		if constexpr (BONES == 1)
			return Position(m0, v);
		else
		{
			__m256 p01 = Positions(m0, (const float *)(bones + blend[1]), v);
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
				__m256 p23 = Positions((const float *)(bones + blend[3]), (const float *)(bones + blend[5]), v);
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

#define SKIN_LOOPS(PATH, TARGET)                                                                                        \
	template <NormalMode MODE, int BONES>                                                                               \
	TARGET INLINE void R_SkinVertex_##PATH(const char *bones, const unsigned short *blend, SkinArrays *a)               \
	{                                                                                                                   \
		__m128 position = PATH::Blend<BONES>(bones, blend, _mm_loadu_ps(a->in->xyz));                                   \
		unsigned long long normals;                                                                                     \
		if constexpr (MODE == NORMALS_KEPT)                                                                             \
			normals = *a->normalsIn++;                                                                                  \
		else                                                                                                            \
			normals = PATH::Normals(a->in->normalTangent, (const float *)(bones + blend[0]));                           \
		if constexpr (MODE != NORMALS_TURN)                                                                             \
			*a->normalsOut++ = normals;                                                                                 \
		_mm_stream_ps(a->out->xyz, position);                                                                           \
		_mm_stream_si128((__m128i *)&a->out->colorTexCoord,                                                             \
		                 _mm_set_epi64x((long long)normals, (long long)a->in->colorTexCoord));                          \
		++a->in;                                                                                                        \
		++a->out;                                                                                                       \
	}                                                                                                                   \
                                                                                                                        \
	template <NormalMode MODE, int BONES>                                                                               \
	TARGET INLINE const unsigned short *R_SkinRun_##PATH(const char *bones, const unsigned short *blend, int count,     \
	                                                     SkinArrays *arrays)                                            \
	{                                                                                                                   \
		SkinArrays a = *arrays;                                                                                         \
		for (; count > 0; --count, blend += BONES * 2 - 1)                                                              \
			R_SkinVertex_##PATH<MODE, BONES>(bones, blend, &a);                                                         \
		*arrays = a;                                                                                                    \
		return blend;                                                                                                   \
	}                                                                                                                   \
                                                                                                                        \
	template <NormalMode MODE>                                                                                          \
	TARGET static __attribute__((noinline)) void R_SkinSurface_##PATH(const XSurfaceSkin *surf, const char *bones,      \
	                                                                  SkinArrays arrays)                                \
	{                                                                                                                   \
		if (*(const unsigned char *)&surf->deformed & 0x40)                                                             \
		{                                                                                                               \
			const unsigned short *blend = surf->vertsBlend;                                                             \
			blend = R_SkinRun_##PATH<MODE, 1>(bones, blend, surf->blendCount[0], &arrays);                              \
			blend = R_SkinRun_##PATH<MODE, 2>(bones, blend, surf->blendCount[1], &arrays);                              \
			blend = R_SkinRun_##PATH<MODE, 3>(bones, blend, surf->blendCount[2], &arrays);                              \
			R_SkinRun_##PATH<MODE, 4>(bones, blend, surf->blendCount[3], &arrays);                                      \
			return;                                                                                                     \
		}                                                                                                               \
		const XRigidVertList *list = surf->vertList;                                                                    \
		for (unsigned int i = 0; i < surf->vertListCount; ++i, ++list)                                                  \
			for (unsigned int vert = list->vertCount; vert; --vert)                                                     \
				R_SkinVertex_##PATH<MODE, 1>(bones, &list->boneOffset, &arrays);                                        \
	}

SKIN_LOOPS(SkinSSE2, )
SKIN_LOOPS(SkinAVX2, AVX2)

static int s_hasAVX2 = -1;  // set to the same value by whichever render worker is first

// Store 1401EF0B0  gfx_d3d/r_model_skin.cpp (R_SkinXSurfaceSkinned, r_model_skin.cpp:3479)
void R_SkinXSurfaceSkinned(const XSurface *xsurf, const void *boneMatrix, const unsigned long long *normalsIn,
                           unsigned long long *normalsOut, void *vertsOut)
{
	const XSurfaceSkin *surf = (const XSurfaceSkin *)xsurf;
	SkinArrays a = {surf->verts0, (GfxPackedVertex *)vertsOut, normalsIn, normalsOut};
	const char *bones = (const char *)boneMatrix;
	if (s_hasAVX2 < 0)
		s_hasAVX2 = Enhanced_CpuHasAVX2();
	if (s_hasAVX2)
	{
		if (!normalsOut)
			R_SkinSurface_SkinAVX2<NORMALS_TURN>(surf, bones, a);
		else if (!normalsIn)
			R_SkinSurface_SkinAVX2<NORMALS_KEEP>(surf, bones, a);
		else
			R_SkinSurface_SkinAVX2<NORMALS_KEPT>(surf, bones, a);
	}
	else if (!normalsOut)
		R_SkinSurface_SkinSSE2<NORMALS_TURN>(surf, bones, a);
	else if (!normalsIn)
		R_SkinSurface_SkinSSE2<NORMALS_KEEP>(surf, bones, a);
	else
		R_SkinSurface_SkinSSE2<NORMALS_KEPT>(surf, bones, a);
}
