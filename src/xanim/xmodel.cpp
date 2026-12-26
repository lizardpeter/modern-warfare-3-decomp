#include "xanim/xmodel.h"

// 82631120  xanim/xmodel.cpp:365  Store 14034EFB0
float XModelGetRadius(const XModel *model)
{
	return model->radius;
}

// 82631128  xanim/xmodel.cpp:376  Store 14034EEF0
void XModelGetBounds(const XModel *model, Bounds *bounds)
{
	*bounds = model->bounds;
}

// 82632588  xanim/xmodel.cpp:2024  Store 14034EEB0
int XModelGetBoneIndex(const XModel *model, unsigned int name, unsigned int offset, unsigned char *index)
{
	for (unsigned int i = 0; i < model->numBones; ++i)
	{
		if (name == model->boneNames[i])
		{
			*index = (unsigned char)(offset + i);
			return 1;
		}
	}
	return 0;
}

// 82632678  xanim/xmodel.cpp:2051  (inlined in the Store build)
// The parent list stores backward distances and omits root bones. A bone is its own ancestor here.
static inline int XModelHasParentBone(const XModel *model, unsigned char parent, unsigned int child)
{
	while (child != parent)
	{
		if (child < model->numRootBones)
			return 0;
		child = (unsigned char)(child - model->parentList[child - model->numRootBones]);
	}
	return 1;
}

// 82632760  xanim/xmodel.cpp:2076  Store 14034EF10
int XModelGetNextChildBoneIndex(const XModel *model, unsigned char parent, unsigned int offset, unsigned char *index)
{
	unsigned int start = *index == 0xFE ? 0 : *index - offset + 1;
	for (unsigned int i = start; i < model->numBones; ++i)
	{
		if (XModelHasParentBone(model, parent, i))
		{
			*index = (unsigned char)(offset + i);
			return 1;
		}
	}
	return 0;
}
