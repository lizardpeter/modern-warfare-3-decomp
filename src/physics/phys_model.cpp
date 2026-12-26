#include "physics/phys_model.h"
#include "xanim/dobj.h"

struct BrushWrapper
{
	Bounds bounds;
};

struct PhysGeomInfo
{
	BrushWrapper *brushWrapper;
	int type;
	vec3_t orientation[3];
	Bounds bounds;
};

struct PhysMass
{
	vec3_t centerOfMass;
	vec3_t momentsOfInertia;
	vec3_t productsOfInertia;
};

struct PhysCollmap
{
	const char *name;
	unsigned int count;
	PhysGeomInfo *geoms;
	PhysMass mass;
	Bounds bounds;
};
static_assert(__builtin_offsetof(PhysGeomInfo, bounds) == 0x30, "PhysGeomInfo::bounds (Store)");
static_assert(__builtin_offsetof(PhysCollmap, mass) == 0x18, "PhysCollmap::mass (Store)");

static inline void CopyBounds(const Bounds &bounds, vec3_t offset, vec3_t halfSize)
{
	for (int i = 0; i < 3; ++i)
		offset[i] = bounds.midPoint[i];
	if (halfSize)
		for (int i = 0; i < 3; ++i)
			halfSize[i] = bounds.halfSize[i];
}

// 8266F518  physics/phys_ode.cpp:1574  Store 14024A040
void Phys_GetCenterOfMassFromDObj(const DObj *obj, vec3_t center)
{
	const PhysCollmap *collmap = DObjGetFirstModel(obj)->physCollmap;
	if (collmap)
	{
		for (int i = 0; i < 3; ++i)
			center[i] = collmap->mass.centerOfMass[i];
	}
	else
	{
		Bounds bounds;
		DObjGetVisibleBounds(obj, &bounds);
		CopyBounds(bounds, center, 0);
	}
}

// 8266F598  physics/phys_ode.cpp:1593  Store 14024A2C0
void Phys_GetTunnelTraceOffsetFromCollmap(const PhysCollmap *collmap, vec3_t offset, vec3_t halfSize)
{
	const PhysGeomInfo &geom = collmap->geoms[0];
	CopyBounds(geom.brushWrapper ? geom.brushWrapper->bounds : geom.bounds, offset, halfSize);
}

// 8266F6E0  physics/phys_ode.cpp:1614  Store 14024A330
void Phys_GetTunnelTraceOffsetFromDObj(const DObj *obj, vec3_t offset, vec3_t halfSize)
{
	const PhysCollmap *collmap = DObjGetFirstModel(obj)->physCollmap;
	if (collmap)
		Phys_GetTunnelTraceOffsetFromCollmap(collmap, offset, halfSize);
	else
	{
		Bounds bounds;
		DObjGetVisibleBounds(obj, &bounds);
		CopyBounds(bounds, offset, halfSize);
	}
}
