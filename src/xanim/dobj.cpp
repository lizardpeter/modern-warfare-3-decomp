#include <string.h>

#include "xanim/dobj.h"
#include "universal/q_shared.h"

// 82617198  xanim/dobj.cpp:806  Store 140340F20
int DObjSkelExistsConst(const DObj *obj, int timeStamp)
{
	return obj->skel.timeStamp == timeStamp && obj->skel.mat != 0;
}

// 826171C0  xanim/dobj.cpp:817  Store 140340F00
void DObjSkelClear(const DObj *obj)
{
	memset(&obj->skel, 0, sizeof(obj->skel));
}

// 826171D0  xanim/dobj.cpp:828  Store 140340F40
void DObjSkelReset(const DObj *obj)
{
	// The two control masks survive a reset.
	memset(obj->skel.partBits.anim, 0, sizeof(obj->skel.partBits.anim));
	memset(obj->skel.partBits.skel, 0, sizeof(obj->skel.partBits.skel));
}

// 82617258  xanim/dobj.cpp:842  Store 1403403E0
void DObjGetBounds(const DObj *obj, Bounds *bounds)
{
	for (int i = 0; i < 3; ++i)
		bounds->halfSize[i] = obj->radius;
	for (int i = 0; i < 3; ++i)
		bounds->midPoint[i] = 0.0f;
}

// 826172E0  xanim/dobj.cpp:850  Store 140340E20
void DObjPhysicsGetBounds(const DObj *obj, Bounds *bounds)
{
	XModelGetBounds(obj->models[0], bounds);
}

// 82617370  xanim/dobj.cpp:859  Store 1403404A0
const XModel *DObjGetFirstModel(const DObj *obj)
{
	return obj->models[0];
}

// 82617380  xanim/dobj.cpp:865  Store 140340B90
void DObjGetVisibleBounds(const DObj *obj, Bounds *bounds)
{
	const XModel *model = obj->models[0];
	for (int i = 0; i < 3; ++i)
	{
		bounds->midPoint[i] = 0.0f;
		bounds->halfSize[i] = -131072.0f;
	}
	for (unsigned int bone = 0; bone < model->numBones; ++bone)
	{
		if (obj->hidePartBits[bone >> 5] & (0x80000000u >> (bone & 31)))
			continue;
		const Bounds &part = model->boneInfo[bone].bounds;
		if (!part.halfSize[0] || !part.halfSize[1] || !part.halfSize[2])
			continue;

		// Round the accumulated center and half-size after every visible bone.
		for (int i = 0; i < 3; ++i)
		{
			float center = part.midPoint[i] + model->baseMat[bone].trans[i];
			float low = bounds->midPoint[i] - bounds->halfSize[i];
			float high = bounds->midPoint[i] + bounds->halfSize[i];
			if (center - part.halfSize[i] <= low)
				low = center - part.halfSize[i];
			if (high <= center + part.halfSize[i])
				high = center + part.halfSize[i];
			bounds->midPoint[i] = (high + low) * 0.5f;
			bounds->halfSize[i] = bounds->midPoint[i] - low;
		}
	}
}

// 82617570  xanim/dobj.cpp:895  Store 140340940
float DObjGetRadius(const DObj *obj)
{
	return obj->radius;
}

// 826175C8  xanim/dobj.cpp:903  Store 140340920
PhysPreset *DObjGetPhysPreset(const DObj *obj)
{
	return obj->models[0]->physPreset;
}

// 82617678  xanim/dobj.cpp:913  Store 1403406D0
const char *DObjGetName(const DObj *obj)
{
	return obj->models[0]->name;
}

// 82618F20  xanim/dobj.cpp:1680  Store 140340DB0
int DObjHasContents(DObj *obj, int mask)
{
	for (int i = 0; i < obj->numModels; ++i)
		if (obj->models[i]->contents & mask)
			return 1;
	return 0;
}

// 82618F68  xanim/dobj.cpp:1696  Store 140340400
int DObjGetContents(const DObj *obj)
{
	int contents = 0;
	for (int i = 0; i < obj->numModels; ++i)
		contents |= XModelGetContents(obj->models[i]);
	return contents;
}

// 82618FC0  xanim/dobj.cpp:1710  Store 140340470
int DObjGetContentsLocal(const DObj *obj)
{
	int contents = 0;
	for (int i = 0; i < obj->numModels; ++i)
		contents |= obj->models[i]->contents;
	return contents;
}

// 82618FF8  xanim/dobj.cpp:1727  Store 140340E50
int DObjSetLocalBoneIndex(DObj *obj, int *partBits, int boneIndex, const vec3_t translation, const vec3_t angles)
{
	if (!DObjSetRotTransIndex(obj, partBits, boneIndex))
		return 0;
	DObjSetLocalTagInternal(obj, translation, angles, boneIndex);
	return 1;
}

// 82619048  xanim/dobj.cpp:1739  Store 1403401F0
int DObjGetBoneIndex(const DObj *obj, unsigned int name, unsigned char *index)
{
	return DObjGetBoneIndexFromStartModel(obj, name, 0, index);
}

// 826191E8  xanim/dobj.cpp:1790  Store 1403402E0
int DObjGetBoneIndexFromStartModel(const DObj *obj, unsigned int name, int startModel, unsigned char *index)
{
	if (*index == 0xFF)
		return 0;

	// A valid cached index wins even if an earlier model contains the same name.
	if (*index < obj->numBones)
	{
		unsigned int local = *index;
		for (int i = 0; i < obj->numModels; ++i)
		{
			const XModel *model = obj->models[i];
			if (i >= startModel && local < model->numBones)
			{
				if (model->boneNames[local] == name)
					return 1;
				break;
			}
			local -= model->numBones;
		}
	}

	unsigned int offset = 0;
	for (int i = 0; i < obj->numModels; ++i)
	{
		const XModel *model = obj->models[i];
		if (i >= startModel && XModelGetBoneIndex(model, name, offset, index))
			return 1;
		offset += model->numBones;
	}
	*index = 0xFF;
	return 0;
}

// 826193A0  xanim/dobj.cpp:1843  Store 140340770
int DObjGetNextChildBoneIndex(const DObj *obj, unsigned char parent, unsigned char *index)
{
	unsigned int previous = *index;
	unsigned int offset = 0;
	for (int i = 0; i < obj->numModels; ++i)
	{
		const XModel *model = obj->models[i];
		if ((*index == 0xFE || previous < model->numBones) && parent < model->numBones &&
		    XModelGetNextChildBoneIndex(model, parent, offset, index))
			return 1;
		previous -= model->numBones;
		parent -= model->numBones;
		offset += model->numBones;
	}
	*index = 0xFF;
	return 0;
}

// 82619518  xanim/dobj.cpp:1901  Store 140340950
unsigned char DObjGetReverseBoneIndex(const DObj *obj, unsigned int name)
{
	unsigned int offset = obj->numBones;
	for (int i = obj->numModels - 1; i >= 0; --i)
	{
		const XModel *model = obj->models[i];
		offset -= model->numBones;
		unsigned char index;
		if (XModelGetBoneIndex(model, name, offset, &index))
			return index;
	}
	return 0xFF;
}

// 82619628  xanim/dobj.cpp:1931  Store 1403406E0
unsigned char DObjGetNextBoneIndex(const DObj *obj, unsigned int name, unsigned char previous)
{
	unsigned int offset = 0;
	for (int i = 0; i < obj->numModels; ++i)
	{
		const XModel *model = obj->models[i];
		unsigned char index;
		if ((previous == 0xFE || previous < offset) && XModelGetBoneIndex(model, name, offset, &index))
			return index;
		offset += model->numBones;
	}
	return 0xFF;
}

// 82619758  xanim/dobj.cpp:1960  Store 140340870
unsigned char DObjGetNextModelBoneIndex(const DObj *obj, const char *modelName, unsigned int name, unsigned char previous)
{
	unsigned int offset = 0;
	for (int i = 0; i < obj->numModels; ++i)
	{
		const XModel *model = obj->models[i];
		unsigned char index;
		if ((previous == 0xFE || previous < offset) && !I_stricmp(modelName, model->name) &&
		    XModelGetBoneIndex(model, name, offset, &index))
			return index;
		offset += model->numBones;
	}
	return 0xFF;
}

// 82619A48  xanim/dobj.cpp:2052  Store 1403409D0
unsigned char DObjGetReverseModelBoneIndex(const DObj *obj, const char *modelName, unsigned int name)
{
	unsigned int offset = obj->numBones;
	for (int i = obj->numModels - 1; i >= 0; --i)
	{
		const XModel *model = obj->models[i];
		offset -= model->numBones;
		unsigned char index;
		if (!I_stricmp(modelName, model->name) && XModelGetBoneIndex(model, name, offset, &index))
			return index;
	}
	return 0xFF;
}

// 82619B70  xanim/dobj.cpp:2086  Store 140340690
unsigned char DObjGetModelRootBoneIndex(const DObj *obj, int modelIndex)
{
	int index = 0;
	for (int i = 0; i < modelIndex; ++i)
		index += obj->models[i]->numBones;
	return (unsigned char)index;
}

// 82619DB8  xanim/dobj.cpp:2150  Store 140340E30
void DObjSetHidePartBits(DObj *obj, const unsigned int partBits[6])
{
	memcpy(obj->hidePartBits, partBits, sizeof(obj->hidePartBits));
}
