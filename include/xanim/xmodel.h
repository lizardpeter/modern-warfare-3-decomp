// xanim/xmodel.cpp and xanim/xmodel_utils.cpp. Store offsets agree with the loader in tools/assets/store_types.h.
#pragma once

#include "universal/com_math.h"

struct Material;
struct PhysCollmap;
struct PhysPreset;
struct XSurface;
struct XModelSurfs;

struct DObjAnimMat
{
	vec4_t quat;
	vec3_t trans;
	float transWeight;
};
static_assert(sizeof(DObjAnimMat) == 0x20, "DObjAnimMat (Store)");

struct XBoneInfo
{
	Bounds bounds;
	float radiusSquared;
};
static_assert(sizeof(XBoneInfo) == 0x1C, "XBoneInfo (Store)");

struct XModelLodInfo
{
	float dist;
	unsigned short numsurfs;
	unsigned short surfIndex;
	XModelSurfs *modelSurfs;
	int partBits[6];
	XSurface *surfs;
	char unknown30[8];
};
static_assert(sizeof(XModelLodInfo) == 0x38, "XModelLodInfo (Store)");

struct XModel
{
	const char *name;
	unsigned char numBones, numRootBones;
	unsigned char numsurfs;
	char unknownB;
	float scale;
	unsigned int noScalePartBits[6];
	unsigned short *boneNames;
	unsigned char *parentList;
	short *quats;
	float *trans;
	unsigned char *partClassification;
	DObjAnimMat *baseMat;
	Material *const *materialHandles;
	XModelLodInfo lodInfo[4];
	signed char maxLoadedLod;
	signed char numLods;
	signed char collLod;
	unsigned char flags;
	char unknown144[0x154 - 0x144];
	int contents;
	XBoneInfo *boneInfo;
	float radius;
	Bounds bounds;
	char unknown17C[0x188 - 0x17C];
	PhysPreset *physPreset;
	PhysCollmap *physCollmap;
	char unknown198[8];
};
static_assert(sizeof(XModel) == 0x1A0, "XModel (Store)");
static_assert(__builtin_offsetof(XModel, boneNames) == 0x28, "XModel::boneNames (Store)");
static_assert(__builtin_offsetof(XModel, materialHandles) == 0x58, "XModel::materialHandles (Store)");
static_assert(__builtin_offsetof(XModel, lodInfo) == 0x60, "XModel::lodInfo (Store)");
static_assert(__builtin_offsetof(XModel, boneInfo) == 0x158, "XModel::boneInfo (Store)");
static_assert(__builtin_offsetof(XModel, bounds) == 0x164, "XModel::bounds (Store)");
static_assert(__builtin_offsetof(XModel, physCollmap) == 0x190, "XModel::physCollmap (Store)");

float XModelGetRadius(const XModel *model);
void XModelGetBounds(const XModel *model, Bounds *bounds);
int XModelGetBoneIndex(const XModel *model, unsigned int name, unsigned int offset, unsigned char *index);
int XModelGetNextChildBoneIndex(const XModel *model, unsigned char parent, unsigned int offset, unsigned char *index);

int XModelGetSurfaces(const XModel *model, XSurface **surfs, int lod);
const XModelLodInfo *XModelGetLodInfo(const XModel *model, int lod);
unsigned int XModelGetSurfCount(const XModel *model, int lod);
Material *const *XModelGetSkins(const XModel *model, int lod);
int XModelGetNumLods(const XModel *model);
int XModelNumBones(const XModel *model);
int XModelGetLodForDist(const XModel *model, float dist, float lodOutDist);
int XModelGetContents(const XModel *model);
