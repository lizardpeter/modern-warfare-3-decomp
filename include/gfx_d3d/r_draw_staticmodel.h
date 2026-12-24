// gfx_d3d/r_draw_staticmodel.h: drawing static models, as far as reconstructed.
#pragma once

#include "gfx_d3d/r_model_lighting.h"
#include "gfx_d3d/r_state.h"
#include "gfx_d3d/r_xsurface.h"

void sub_1401D6FE0(GfxCmdBufState *state, const XSurface *surf);

struct Material;
struct XModel  // as far as read (tools/assets/store_types.h has all of it)
{
	const char *name;
	unsigned char numBones, numRootBones;
	unsigned char numsurfs;                // of all levels of detail together
	char unknownB[0x58 - 0xB];
	const Material *const *materialHandles;  // one a surface
};
static_assert(__builtin_offsetof(XModel, materialHandles) == 0x58, "XModel::materialHandles (Store)");

// A static model as the world places it (GfxStaticModelDrawInst, as far as read).
struct GfxStaticModelDrawInst
{
	float origin[3];                // placement: GfxPackedPlacement
	float axis[3][3];
	float scale;
	char unknown34[0x38 - 0x34];
	const XModel *model;
	char unknown40[0x42 - 0x40];
	unsigned short lightingHandle;  // 1: lit by its ground lighting alone
	char unknown44[0x48 - 0x44];
	unsigned int groundLighting;    // GfxColor
	unsigned short cacheId[4];      // where its surfaces are in the static model cache, per level of detail; 0: nowhere
	char unknown54[0x58 - 0x54];
};
static_assert(sizeof(GfxStaticModelDrawInst) == 0x58, "GfxStaticModelDrawInst (Store)");

// The static models drawn with one model's surfaces (a list entry found by a surface's packed position: 12 bits of
// list position in 4-byte steps, then 4 bits of surface).
struct GfxStaticModelList
{
	const XSurface *surfs;
	unsigned short count;
	unsigned short smodels[1];  // world indexes; in a pre-tessellated list, the first one's cache index plus 1
};
struct GfxPreTessModelList
{
	const XSurface *surfs;
	unsigned short count;
	unsigned short cachedIndex;
	int baseIndex;
};

// The packed surface positions being walked.
struct GfxSModelSurfIter
{
	const char *lists;
	const unsigned short *current;
};

// GfxStaticModelDrawStream, as far as read.
struct GfxStaticModelDrawStream
{
	GfxSModelSurfIter *smodelSurfIter;
	unsigned short smodelSurfHeader[2];  // the top 4 bits of the second: how many surfaces follow, less 1
	char unknownC[0x10 - 0xC];
	const char *lists;
	char unknown18[0x28 - 0x18];
	const XSurface *localSurf;
	unsigned int smodelCount;
	const unsigned short *smodelList;
};
static_assert(__builtin_offsetof(GfxStaticModelDrawStream, smodelList) == 0x38, "smodelList (Store)");

struct GfxSurface;
struct GfxWorld
{
	char unknown0[0x118];
	const unsigned short *indices;                  // draw.indices
	char unknown120[0x2B8 - 0x120];
	unsigned int smodelCount;                       // dpvs.smodelCount
	char unknown2BC[0x330 - 0x2BC];
	const GfxSurface *surfaces;                     // dpvs.surfaces
	char unknown338[0x340 - 0x338];
	const GfxStaticModelDrawInst *smodelDrawInsts;  // dpvs.smodelDrawInsts
};
static_assert(__builtin_offsetof(GfxWorld, indices) == 0x118, "GfxWorld::draw.indices (Store)");
static_assert(__builtin_offsetof(GfxStaticModelDrawInst, cacheId) == 0x4C, "GfxStaticModelDrawInst::cacheId (Store)");
static_assert(__builtin_offsetof(GfxWorld, smodelCount) == 0x2B8, "GfxWorld::dpvs.smodelCount (Store)");
static_assert(__builtin_offsetof(GfxWorld, surfaces) == 0x330, "GfxWorld::dpvs.surfaces (Store)");
static_assert(__builtin_offsetof(GfxWorld, smodelDrawInsts) == 0x340, "GfxWorld::dpvs.smodelDrawInsts (Store)");

extern const GfxWorld *data_144431BB0;               // rgp.world
extern IDirect3DVertexBuffer9 *data_14419D0F0;       // gfxBuf.smodelCacheVb

void R_DrawStaticModel_SetPlacement(const GfxStaticModelDrawInst *drawInst, GfxCmdBufSourceState *source);
void sub_1401D5190(GfxStaticModelDrawStream *drawStream, const GfxCmdBufContext *prepassContext);
void sub_1401D5BC0(GfxSModelSurfIter *iter, const GfxCmdBufContext *context);
void sub_1401D5E90(GfxSModelSurfIter *iter, unsigned int header, const GfxCmdBufContext *context);
