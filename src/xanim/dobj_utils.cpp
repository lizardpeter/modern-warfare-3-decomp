#include <math.h>
#include <string.h>

#include "xanim/dobj.h"

// 8261CAD0  xanim/dobj_utils.cpp:30  Store 140343F40
DObjAnimMat *DObjGetRotTransArray(const DObj *obj)
{
	return obj->skel.mat;
}

// 8261CB28  xanim/dobj_utils.cpp:43  Store 140343F20
int DObjGetNumModels(const DObj *obj)
{
	return obj->numModels;
}

// 8261D1B0  xanim/dobj_utils.cpp:218  Store 140343E80
void DObjGetBoneInfo(const DObj *obj, XBoneInfo **boneInfo)
{
	for (int i = 0; i < obj->numModels; ++i)
	{
		XModel *model = obj->models[i];
		for (int j = 0; j < model->numBones; ++j)
			*boneInfo++ = &model->boneInfo[j];
	}
}

// 8261D210  xanim/dobj_utils.cpp:238  Store 1403442C0
int DObjNumBones(const DObj *obj)
{
	return obj->numBones;
}

// 8261D218  xanim/dobj_utils.cpp:268  Store 140343F50
void DObjGetSetBones(const DObj *obj, int partBits[6])
{
	for (int i = 0; i < 6; ++i)
		partBits[i] = (int)obj->skel.partBits.anim[i];
}

static inline unsigned int BoneMask(int boneIndex)
{
	return 0x80000000u >> (boneIndex & 31);
}

// 8261D340  xanim/dobj_utils.cpp:308  Store 140343CA0
void DObjClearBoneSetBit(const DObj *obj, int boneIndex)
{
	unsigned int mask = ~BoneMask(boneIndex);
	obj->skel.partBits.anim[boneIndex >> 5] &= mask;
	obj->skel.partBits.skel[boneIndex >> 5] &= mask;
}

// 8261E458  xanim/dobj_utils.cpp:332  Store 140343F30
unsigned int DObjGetRootBoneCount(const DObj *obj)
{
	return obj->models[0]->numRootBones;
}

// 8261D3F8  xanim/dobj_utils.cpp:347  Store 140344590
int DObjSetRotTransIndex(const DObj *obj, const int partBits[6], int boneIndex)
{
	int word = boneIndex >> 5;
	unsigned int mask = BoneMask(boneIndex);
	if (!(partBits[word] & mask) || (obj->skel.partBits.anim[word] & mask))
		return 0;
	obj->skel.partBits.anim[word] |= mask;
	return 1;
}

// 8261D588  xanim/dobj_utils.cpp:382  Store 1403445E0
bool DObjSetSkelRotTransIndex(const DObj *obj, const int partBits[6], int boneIndex)
{
	int word = boneIndex >> 5;
	unsigned int mask = BoneMask(boneIndex);
	// The original returns true for a bone outside the requested mask, leaving both sets untouched.
	if (partBits[word] & mask)
	{
		if (obj->skel.partBits.anim[word] & mask)
			return false;
		obj->skel.partBits.skel[word] |= mask;
		obj->skel.partBits.anim[word] |= mask;
	}
	return true;
}

// 8261D720  xanim/dobj_utils.cpp:470  Store 140343F10
XModel *DObjGetModel(const DObj *obj, int modelIndex)
{
	return obj->models[modelIndex];
}

// 8261D7D8  xanim/dobj_utils.cpp:530  (inlined in the Store build)
static inline void DObjSetAngles(DObjAnimMat *mat, const vec3_t angles)
{
	// Half angles are rounded to float before the double-precision trig calls.
	float yaw = angles[YAW] * 0.008726646f;
	float pitch = angles[PITCH] * 0.008726646f;
	float roll = angles[ROLL] * 0.008726646f;
	float sy = (float)sin(yaw), cy = (float)cos(yaw);
	float sp = (float)sin(pitch), cp = (float)cos(pitch);
	float sr = (float)sin(roll), cr = (float)cos(roll);
	mat->quat[0] = (-sp * sy) * cr + (cp * cy) * sr;
	mat->quat[1] = (sp * cy) * cr + (cp * sy) * sr;
	mat->quat[2] = (cp * sy) * cr - (sp * cy) * sr;
	mat->quat[3] = (cp * cy) * cr - (-sp * sy) * sr;
}

// 8261D8F0  xanim/dobj_utils.cpp:571  Store 140344620
void DObjSetTrans(DObjAnimMat *mat, const vec3_t translation)
{
	mat->transWeight = 0.0f;
	for (int i = 0; i < 3; ++i)
		mat->trans[i] = translation[i];
}

// 8261E5C0  xanim/dobj_utils.cpp:505  Store 1403443B0
void DObjSetLocalTagInternal(const DObj *obj, const vec3_t translation, const vec3_t angles, int boneIndex)
{
	if (!obj->skel.mat)
		return;

	DObjAnimMat *mat = &obj->skel.mat[boneIndex];
	if (angles)
		DObjSetAngles(mat, angles);
	else
	{
		mat->quat[0] = mat->quat[1] = mat->quat[2] = 0.0f;
		mat->quat[3] = 1.0f;
	}
	DObjSetTrans(mat, translation);
}

// 8261E680  xanim/dobj_utils.cpp:420  Store 1403442D0
void DObjSetControlTagAngles(const DObj *obj, int partBits[6], unsigned int boneIndex, vec3_t angles)
{
	if (boneIndex < 0xFE && DObjSetRotTransIndex(obj, partBits, boneIndex))
	{
		obj->skel.partBits.control[boneIndex >> 5] |= BoneMask(boneIndex);
		const vec3_t zero = {0, 0, 0};
		DObjSetLocalTagInternal(obj, zero, angles, boneIndex);
	}
}

// 8261E710  xanim/dobj_utils.cpp:486  Store 140344340
void DObjSetLocalTag(const DObj *obj, int partBits[6], unsigned int boneIndex, const vec3_t translation, const vec3_t angles)
{
	if (boneIndex < 0xFE && DObjSetRotTransIndex(obj, partBits, boneIndex))
		DObjSetLocalTagInternal(obj, translation, angles, boneIndex);
}

// 8261DF20  xanim/dobj_utils.cpp:767  Store 140344670
int DObjSkelExists(const DObj *obj, int timeStamp)
{
	if (obj->skel.timeStamp == timeStamp)
		return obj->skel.mat != 0;
	DObjSkelClear(obj);
	return 0;
}

// 8261DF78  xanim/dobj_utils.cpp:776  Store 140343CD0
void DObjClearSkel(const DObj *obj)
{
	memset(&obj->skel.partBits, 0, sizeof(obj->skel.partBits));
}

// 8261DF88  xanim/dobj_utils.cpp:782  Store 1403446B0
int DObjSkelIsBoneUpToDate(const DObj *obj, int boneIndex)
{
	return (obj->skel.partBits.skel[boneIndex >> 5] & BoneMask(boneIndex)) != 0;
}

// 8261E028  xanim/dobj_utils.cpp:795  Store 140344640
int DObjSkelAreBonesUpToDate(const DObj *obj, int partBits[6])
{
	for (int i = 0; i < 6; ++i)
		if (partBits[i] & ~obj->skel.partBits.skel[i])
			return 0;
	return 1;
}

// 8261E0E0  xanim/dobj_utils.cpp:816  Store 140343E70
int DObjGetAllocSkelSize(const DObj *obj)
{
	return obj->numBones * sizeof(DObjAnimMat);
}

// 8261E170  xanim/dobj_utils.cpp:824  Store 140343E60
void DObjCreateSkel(const DObj *obj, char *buffer, int timeStamp)
{
	obj->skel.mat = (DObjAnimMat *)buffer;
	obj->skel.timeStamp = timeStamp;
}

// 8261E340  xanim/dobj_utils.cpp:873  Store 140343EF0
void DObjGetHidePartBits(const DObj *obj, unsigned int partBits[6])
{
	memcpy(partBits, obj->hidePartBits, sizeof(obj->hidePartBits));
}

// 8261E3F0  xanim/dobj_utils.cpp:902  Store 1403446E0
void DObjUnlock(const DObj *obj)
{
	obj->locked = 0;
}
