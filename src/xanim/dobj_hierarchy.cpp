#include <string.h>

#include "script/scr_stringlist.h"
#include "xanim/dobj.h"

// SL stores the duplicate-bone map as six words of flags followed by pairs of one-based indices.
struct DObjDuplicateParts
{
	unsigned int bits[6];
	unsigned char pairs[2];
};

static inline int ModelParent(const DObj *obj, int modelIndex)
{
	// One byte per model follows the pointer array in the same allocation.
	const unsigned char *parents = (const unsigned char *)(obj->models + obj->numModels);
	return parents[modelIndex];
}

static int FindModel(const DObj *obj, int boneIndex, int offsets[32])
{
	int offset = 0;
	for (int i = 0; i < obj->numModels; ++i)
	{
		offsets[i] = offset;
		offset += obj->models[i]->numBones;
		if (boneIndex < offset)
			return i;
	}
	return obj->numModels;
}

static inline unsigned int PartMask(int boneIndex)
{
	return 0x80000000u >> (boneIndex & 31);
}

static int ParentBone(const DObj *obj, const DObjDuplicateParts *duplicates, int boneIndex, int modelIndex, int offset)
{
	if (duplicates->bits[boneIndex >> 5] & PartMask(boneIndex))
	{
		const unsigned char *pair = duplicates->pairs;
		while (pair[0] - 1 != boneIndex)
			pair += 2;
		return pair[1] - 1;
	}

	const XModel *model = obj->models[modelIndex];
	int child = boneIndex - offset - model->numRootBones;
	if (child < 0)
		return ModelParent(obj, modelIndex);
	return boneIndex - model->parentList[child];
}

// 82616770  xanim/dobj.cpp:366  Store 1403404B0
void DObjGetHierarchyBits(const DObj *obj, int boneIndex, int partBits[6])
{
	memset(partBits, 0, sizeof(int) * 6);
	const DObjDuplicateParts *duplicates = (const DObjDuplicateParts *)SL_ConvertToString(obj->duplicateParts);
	int offsets[32];
	int modelIndex = FindModel(obj, boneIndex, offsets);
	if (modelIndex == obj->numModels)
		return;

	partBits[0] = (int)0x80000000u;
	for (;;)
	{
		partBits[boneIndex >> 5] |= PartMask(boneIndex);
		boneIndex = ParentBone(obj, duplicates, boneIndex, modelIndex, offsets[modelIndex]);
		if (boneIndex == 0xFF)
			return;
		while (boneIndex < offsets[modelIndex])
			--modelIndex;
	}
}

// 826178F0  xanim/dobj.cpp:1057  Store 140340620
const char *DObjGetModelParentBoneName(const DObj *obj, int modelIndex)
{
	int parent = ModelParent(obj, modelIndex);
	for (int i = 0; i < obj->numModels; ++i)
	{
		const XModel *model = obj->models[i];
		if (parent < model->numBones)
			return SL_ConvertToString(model->boneNames[parent]);
		parent -= model->numBones;
	}
	return 0;
}

// 8261D918  xanim/dobj_utils.cpp:583  Store 140343CF0
void DObjCompleteHierarchyBits(const DObj *obj, int partBits[6])
{
	int boneIndex = obj->numBones - 1;
	const DObjDuplicateParts *duplicates = (const DObjDuplicateParts *)SL_ConvertToString(obj->duplicateParts);
	int offsets[32];
	int modelIndex = FindModel(obj, boneIndex, offsets);
	partBits[0] |= 0x80000000u;
	// Parents precede their children, so the reverse walk visits each newly marked ancestor.
	for (; modelIndex >= 0; --modelIndex)
	{
		for (; boneIndex >= offsets[modelIndex]; --boneIndex)
		{
			if (!(partBits[boneIndex >> 5] & PartMask(boneIndex)))
				continue;
			int parent = ParentBone(obj, duplicates, boneIndex, modelIndex, offsets[modelIndex]);
			if (parent != 0xFF)
				partBits[parent >> 5] |= PartMask(parent);
		}
	}
}
