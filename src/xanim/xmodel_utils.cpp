#include "xanim/xmodel.h"

// 826342C0  xanim/xmodel_utils.cpp:57  Store 140350A40
int XModelGetSurfaces(const XModel *model, XSurface **surfs, int lod)
{
	*surfs = model->lodInfo[lod].surfs;
	return model->lodInfo[lod].numsurfs;
}

// 826345D8  xanim/xmodel_utils.cpp:118  Store 1403509E0
const XModelLodInfo *XModelGetLodInfo(const XModel *model, int lod)
{
	return &model->lodInfo[lod];
}

// 82634660  xanim/xmodel_utils.cpp:168  Store 140350A30
unsigned int XModelGetSurfCount(const XModel *model, int lod)
{
	return model->lodInfo[lod].numsurfs;
}

// 826346E8  xanim/xmodel_utils.cpp:185  Store 140350A10
Material *const *XModelGetSkins(const XModel *model, int lod)
{
	return model->materialHandles + model->lodInfo[lod].surfIndex;
}

// 82634780  xanim/xmodel_utils.cpp:211  Store 140350A00
int XModelGetNumLods(const XModel *model)
{
	return model->numLods;
}

// 826347B0  xanim/xmodel_utils.cpp:237  Store 140350A60
int XModelNumBones(const XModel *model)
{
	return model->numBones;
}

// 82634810  xanim/xmodel_utils.cpp:261  Store 140350970
int XModelGetLodForDist(const XModel *model, float dist, float lodOutDist)
{
	int last = model->numLods - 1;
	for (int lod = model->maxLoadedLod; lod < last; ++lod)
		if (model->lodInfo[lod].dist > dist)
			return lod;
	if (model->maxLoadedLod <= last && model->lodInfo[last].dist > lodOutDist)
		return last;
	return -1;
}

// 82634A80  xanim/xmodel_utils.cpp:341  Store 140350960
int XModelGetContents(const XModel *model)
{
	return model->contents;
}
