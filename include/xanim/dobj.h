// xanim/dobj.cpp and xanim/dobj_utils.cpp. The skeleton is mutable even on a const DObj.
#pragma once

#include "xanim/xmodel.h"

struct XAnimTree;
struct DSkelPartBits
{
	unsigned int anim[6];
	unsigned int control[6];
	unsigned int worldCtrl[6];
	unsigned int skel[6];
};

struct DSkel
{
	DSkelPartBits partBits;
	int timeStamp;
	DObjAnimMat *mat;
};
static_assert(sizeof(DSkel) == 0x70, "DSkel (Store)");

struct DObj
{
	XAnimTree *tree;
	unsigned short duplicateParts;
	unsigned short entnum;
	unsigned char duplicatePartsSize;
	unsigned char numModels;
	unsigned char numBones;
	unsigned char flags;
	unsigned int ignoreCollision;
	mutable volatile int locked;
	mutable DSkel skel;
	float radius;
	unsigned int hidePartBits[6];
	XModel **models;
};
static_assert(__builtin_offsetof(DObj, skel) == 0x18, "DObj::skel (Store)");
static_assert(__builtin_offsetof(DObj, radius) == 0x88, "DObj::radius (Store)");
static_assert(__builtin_offsetof(DObj, models) == 0xA8, "DObj::models (Store)");
static_assert(sizeof(DObj) == 0xB0, "DObj (Store)");

int DObjSkelExistsConst(const DObj *obj, int timeStamp);
void DObjSkelClear(const DObj *obj);
void DObjSkelReset(const DObj *obj);
void DObjGetBounds(const DObj *obj, Bounds *bounds);
void DObjPhysicsGetBounds(const DObj *obj, Bounds *bounds);
const XModel *DObjGetFirstModel(const DObj *obj);
void DObjGetVisibleBounds(const DObj *obj, Bounds *bounds);
float DObjGetRadius(const DObj *obj);
PhysPreset *DObjGetPhysPreset(const DObj *obj);
const char *DObjGetName(const DObj *obj);
int DObjHasContents(DObj *obj, int mask);
int DObjGetContents(const DObj *obj);
int DObjGetContentsLocal(const DObj *obj);
int DObjSetLocalBoneIndex(DObj *obj, int *partBits, int boneIndex, const vec3_t translation, const vec3_t angles);
int DObjGetBoneIndex(const DObj *obj, unsigned int name, unsigned char *index);
int DObjGetBoneIndexFromStartModel(const DObj *obj, unsigned int name, int startModel, unsigned char *index);
int DObjGetNextChildBoneIndex(const DObj *obj, unsigned char parent, unsigned char *index);
unsigned char DObjGetReverseBoneIndex(const DObj *obj, unsigned int name);
unsigned char DObjGetNextBoneIndex(const DObj *obj, unsigned int name, unsigned char previous);
unsigned char DObjGetNextModelBoneIndex(const DObj *obj, const char *modelName, unsigned int name, unsigned char previous);
unsigned char DObjGetReverseModelBoneIndex(const DObj *obj, const char *modelName, unsigned int name);
unsigned char DObjGetModelRootBoneIndex(const DObj *obj, int modelIndex);
void DObjSetHidePartBits(DObj *obj, const unsigned int partBits[6]);

DObjAnimMat *DObjGetRotTransArray(const DObj *obj);
int DObjGetNumModels(const DObj *obj);
void DObjGetBoneInfo(const DObj *obj, XBoneInfo **boneInfo);
int DObjNumBones(const DObj *obj);
void DObjGetSetBones(const DObj *obj, int partBits[6]);
void DObjClearBoneSetBit(const DObj *obj, int boneIndex);
unsigned int DObjGetRootBoneCount(const DObj *obj);
int DObjSetRotTransIndex(const DObj *obj, const int partBits[6], int boneIndex);
bool DObjSetSkelRotTransIndex(const DObj *obj, const int partBits[6], int boneIndex);
XModel *DObjGetModel(const DObj *obj, int modelIndex);
void DObjSetTrans(DObjAnimMat *mat, const vec3_t translation);
void DObjSetLocalTagInternal(const DObj *obj, const vec3_t translation, const vec3_t angles, int boneIndex);
void DObjSetControlTagAngles(const DObj *obj, int partBits[6], unsigned int boneIndex, vec3_t angles);
void DObjSetLocalTag(const DObj *obj, int partBits[6], unsigned int boneIndex, const vec3_t translation, const vec3_t angles);
int DObjSkelExists(const DObj *obj, int timeStamp);
void DObjClearSkel(const DObj *obj);
int DObjSkelIsBoneUpToDate(const DObj *obj, int boneIndex);
int DObjSkelAreBonesUpToDate(const DObj *obj, int partBits[6]);
int DObjGetAllocSkelSize(const DObj *obj);
void DObjCreateSkel(const DObj *obj, char *buffer, int timeStamp);
void DObjGetHidePartBits(const DObj *obj, unsigned int partBits[6]);
void DObjUnlock(const DObj *obj);

void DObjGetHierarchyBits(const DObj *obj, int boneIndex, int partBits[6]);
void DObjCompleteHierarchyBits(const DObj *obj, int partBits[6]);
const char *DObjGetModelParentBoneName(const DObj *obj, int modelIndex);
