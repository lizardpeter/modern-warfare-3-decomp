// physics/phys_ode.cpp: the game's rigid body layer. Body IDs in this build pass through to ODE
// as 64-bit pointers. The reference casts the corresponding 32-bit integers to dxBody *.
#define IW5_ASSERT_FILE "c:\\trees\\iw5build4-iw\\iw5\\code_source\\src\\physics\\phys_ode.cpp"
#include <iw5_assert.h>
#include <math.h>

#include "physics/phys_ode.h"
#include "qcommon/dvar.h"

// The physics objects below expose only the fields accessed by the game. The ODE routines are
// the original's, linked through records/library.tsv and the IW-specific entries in records/names.tsv.
struct dxGeom
{
	void *vtable;
	int type;
};

struct dxWorld;
struct dxBody
{
	dxBody *next;
	char unknown8[0x20 - 8];
	dxWorld *world;
	char unknown28[0x84 - 0x28];
	float invI[12];
	float invMass;
};
static_assert(__builtin_offsetof(dxBody, invI) == 0x84, "dxBody::invI (Store)");
static_assert(__builtin_offsetof(dxBody, invMass) == 0xB4, "dxBody::invMass (Store)");

struct dxWorld
{
	dxBody *firstbody;
	char unknown8[0x14D70 - 8];
};

struct PhysObjUserData
{
	vec3_t translation;
	dxBody *body;
	vec3_t savedPos;
	vec3_t savedRot[3];
	vec3_t lastTunnelTracePos;
	int sndClass;
	float friction;
	float bounce;
	int state;
	vec3_t contactCentroid;
};
static_assert(__builtin_offsetof(PhysObjUserData, savedPos) == 0x18, "PhysObjUserData::savedPos (Store)");
static_assert(__builtin_offsetof(PhysObjUserData, lastTunnelTracePos) == 0x48, "PhysObjUserData::lastTunnelTracePos");
static_assert(__builtin_offsetof(PhysObjUserData, contactCentroid) == 0x64, "PhysObjUserData::contactCentroid");

struct Jitter
{
	vec3_t origin;
	float innerRadiusSq;
	float outerRadiusSq;
	float innerRadius;
	float outerRadius;
	float minDisplacement;
	float maxDisplacement;
};

struct PhysWorldData
{
	int timeLastSnapshot;
	int timeLastUpdate;
	float timeNowLerpFrac;
	void (*collisionCallback)();
	void (*postFrameCallback)();
	void (*impactCallback)(int, const vec3_t, float, bool);
	void (*glassCallback)(const float *, const float *);
	int numJitterRegions;
	Jitter jitterRegions[5];
	vec3_t gravityDirection;
	int clipMask;
	bool useContactCentroids;
	bool doInterBodyCollisions;
	float contactSurfaceLevel;
	float frictionScale;
	float constraintForceMixing;
	float errorReduction;
	float constraintForceMixingRagdoll;
	float errorReductionRagdoll;
	float constraintForceMixingVehicle;
	float errorReductionVehicle;
	float constraintForceMixingVehicleSoft;
	float errorReductionVehicleSoft;
	char unknown124[0x130 - 0x124];
};
static_assert(sizeof(PhysWorldData) == 0x130, "PhysWorldData stride (Store)");
static_assert(__builtin_offsetof(PhysWorldData, gravityDirection) == 0xE8, "PhysWorldData::gravityDirection");
static_assert(__builtin_offsetof(PhysWorldData, constraintForceMixing) == 0x104, "PhysWorldData::constraintForceMixing");

struct PhysGlob
{
	dxWorld world[PHYS_WORLD_COUNT];
	PhysWorldData worldData[PHYS_WORLD_COUNT];
};
static_assert(__builtin_offsetof(PhysGlob, worldData) == 0x68330, "PhysGlob::worldData (Store)");

extern PhysGlob physGlob;
extern int g_phys_msecStep[PHYS_WORLD_COUNT];
extern const dvar_t *phys_gravity;
extern const dvar_t *phys_gravity_ragdoll;
extern const dvar_t *phys_autoDisableFastLinear;
extern const dvar_t *phys_autoDisableFastAngular;
extern const dvar_t *phys_autoDisableFastTime;

extern "C"
{
	const float *lib_ode_dBodyGetPosition(dxBody *body);
	const float *lib_ode_dBodyGetRotation(dxBody *body);
	const float *lib_ode_dBodyGetLinearVel(dxBody *body);
	const float *lib_ode_dBodyGetAngularVel(dxBody *body);
	PhysObjUserData *lib_ode_dBodyGetData(dxBody *body);
	void lib_ode_dBodySetPosition(dxBody *body, float x, float y, float z);
	void lib_ode_dBodySetRotation(dxBody *body, const float *matrix);
	void lib_ode_dBodySetLinearVel(dxBody *body, float x, float y, float z);
	void lib_ode_dBodySetAngularVel(dxBody *body, float x, float y, float z);
	void lib_ode_dBodySetAutoDisableFlag(dxBody *body, int flag);
	void lib_ode_dBodySetAutoDisableLinearThreshold(dxBody *body, float threshold);
	void lib_ode_dBodySetAutoDisableAngularThreshold(dxBody *body, float threshold);
	void lib_ode_dBodySetAutoDisableTime(dxBody *body, float time);
	void lib_ode_dBodyAddRelTorque(dxBody *body, float x, float y, float z);
	void lib_ode_dBodyAddForceAtPos(dxBody *body, float fx, float fy, float fz, float px, float py, float pz);
	void lib_ode_dBodyEnable(dxBody *body);
	bool lib_ode_dBodyIsEnabled(dxBody *body);
	dxGeom *lib_ode_dGeomGetBodyNext(dxGeom *geom);
	dxGeom *ODE_BodyGetFirstGeom(dxBody *body);
	void ODE_GeomGetAAContainedBox(dxGeom *geom, Bounds *bounds);
	void ODE_GeomTransformGetOffset(dxGeom *geom, vec3_t offset);
	void ODE_GeomTransformSetOffset(dxGeom *geom, const vec3_t offset);
	bool ODE_BodyGetSoftContactsFlag(dxBody *body);
	void ODE_BodySetBreaksGlass(dxBody *body, bool flag);
}

static inline void Copy3(const vec3_t from, vec3_t to)
{
	to[0] = from[0];
	to[1] = from[1];
	to[2] = from[2];
}

// ODE stores padded rows. The engine's three basis vectors are their columns.
static inline void Phys_OdeMatrix3ToAxis(const float *matrix, vec3_t axis[3])
{
	for (int i = 0; i < 3; ++i)
	{
		axis[i][0] = matrix[i];
		axis[i][1] = matrix[4 + i];
		axis[i][2] = matrix[8 + i];
	}
}

static inline void Phys_AxisToOdeMatrix3(const vec3_t axis[3], float *matrix)
{
	for (int i = 0; i < 3; ++i)
	{
		matrix[4 * i] = axis[0][i];
		matrix[4 * i + 1] = axis[1][i];
		matrix[4 * i + 2] = axis[2][i];
		matrix[4 * i + 3] = 0.0f;
	}
}

// 8266E000  physics/phys_ode.cpp:384  Store 14024A460
PhysWorldData *Phys_GetWorldData(unsigned int worldIndex)
{
	return &physGlob.worldData[worldIndex];
}

// 8266E388  physics/phys_ode.cpp:498  Store 14024C8F0
void Phys_ObjGetRotation(dxBody *body, vec3_t axis[3])
{
	Phys_OdeMatrix3ToAxis(lib_ode_dBodyGetRotation(body), axis);
}

// 8266EA88  physics/phys_ode.cpp:869  Store 14024C7C0
void Phys_ObjGetPositionFromCenterOfMass(dxBody *body, const vec3_t axis[3], const vec3_t center, vec3_t origin)
{
	const PhysObjUserData *data = lib_ode_dBodyGetData(body);
	vec3_t offset;
	Vec3RotateTranspose(data->translation, axis, offset);
	for (int i = 0; i < 3; ++i)
		origin[i] = offset[i] + center[i];
}

// 8266EB20  physics/phys_ode.cpp:882  Store 14024C210
void Phys_ObjGetCenterOfMassFromObjOrigin(dxBody *body, const vec3_t origin, vec3_t center)
{
	const PhysObjUserData *data = lib_ode_dBodyGetData(body);
	vec3_t axis[3], offset;
	Phys_ObjGetRotation(body, axis);
	Vec3RotateTranspose(data->translation, axis, offset);
	for (int i = 0; i < 3; ++i)
		center[i] = origin[i] - offset[i];
}

// 8266EBF0  physics/phys_ode.cpp:898  Store 14024D560
void Phys_ObjUpdateTunnelTracePos(dxBody *body, const vec3_t center, const vec3_t axis[3])
{
	dxGeom *geom = ODE_BodyGetFirstGeom(body);
	if (geom)
	{
		Bounds bounds;
		vec3_t offset;
		ODE_GeomGetAAContainedBox(geom, &bounds);
		Vec3RotateTranspose(bounds.midPoint, axis, offset);
		PhysObjUserData *data = lib_ode_dBodyGetData(body);
		for (int i = 0; i < 3; ++i)
			data->lastTunnelTracePos[i] = offset[i] + center[i];
	}
}

// 8266ECF0  physics/phys_ode.cpp:924  Store 140248280
void Phys_AdjustForNewCenterOfMass(dxBody *body, const vec3_t centerOfMass, bool keepPosition)
{
	iassert_at(936, body);
	iassert_at(937, centerOfMass);
	PhysObjUserData *data = lib_ode_dBodyGetData(body);
	iassert_at(941, data);

	vec3_t axis[3], origin, delta;
	Phys_ObjGetRotation(body, axis);
	Phys_ObjGetPositionFromCenterOfMass(body, axis, lib_ode_dBodyGetPosition(body), origin);
	for (int i = 0; i < 3; ++i)
	{
		delta[i] = -data->translation[i] - centerOfMass[i];
		data->translation[i] = -centerOfMass[i];
	}
	for (dxGeom *geom = ODE_BodyGetFirstGeom(body); geom; geom = lib_ode_dGeomGetBodyNext(geom))
	{
		if (geom->type == 1) // dGeomTransformClass
		{
			vec3_t offset;
			ODE_GeomTransformGetOffset(geom, offset);
			for (int i = 0; i < 3; ++i)
				offset[i] += delta[i];
			ODE_GeomTransformSetOffset(geom, offset);
		}
	}
	if (!keepPosition)
	{
		vec3_t center;
		Vec3RotateTranspose(centerOfMass, axis, center);
		for (int i = 0; i < 3; ++i)
			center[i] += origin[i];
		lib_ode_dBodySetPosition(body, center[0], center[1], center[2]);
		Phys_ObjUpdateTunnelTracePos(body, center, axis);
		Copy3(center, data->savedPos);
	}
}

// 82676CF0  physics/phys_ode.cpp:1225  Store 14024CE20
void Phys_ObjSetOrientation(dxBody *body, const vec3_t origin, const vec3_t axis[3])
{
	PhysObjUserData *data = lib_ode_dBodyGetData(body);
	// The Store build retains the reads of the previous state, even though it discards the results.
	vec3_t oldOrigin, oldAxis[3];
	Phys_ObjGetPosition(body, oldOrigin, oldAxis);
	lib_ode_dBodyGetRotation(body);

	vec3_t offset, center;
	Vec3RotateTranspose(data->translation, axis, offset);
	for (int i = 0; i < 3; ++i)
		center[i] = origin[i] - offset[i];
	float matrix[12];
	Phys_AxisToOdeMatrix3(axis, matrix);
	Copy3(center, data->savedPos);
	AxisCopy(axis, data->savedRot);
	lib_ode_dBodySetPosition(body, center[0], center[1], center[2]);
	lib_ode_dBodySetRotation(body, matrix);
	Phys_ObjUpdateTunnelTracePos(body, center, axis);
}

// 8266F798  physics/phys_ode.cpp:1664  Store 14024C1B0
void Phys_ObjGetAngularVelocityRaw(dxBody *body, vec3_t velocity)
{
	Copy3(lib_ode_dBodyGetAngularVel(body), velocity);
}

// 8266F818  physics/phys_ode.cpp:1678  Store 14024CBC0
void Phys_ObjSetAngularVelocity(dxBody *body, const vec3_t velocity)
{
	lib_ode_dBodySetAngularVel(body, velocity[2], velocity[0], velocity[1]);
}

// 8266F908  physics/phys_ode.cpp:1692  Store 14024CBE0
void Phys_ObjSetAngularVelocityRaw(dxBody *body, const vec3_t velocity)
{
	lib_ode_dBodySetAngularVel(body, velocity[0], velocity[1], velocity[2]);
}

// 8266F980  physics/phys_ode.cpp:1704  Store 14024CFC0
void Phys_ObjSetVelocity(dxBody *body, const vec3_t velocity)
{
	lib_ode_dBodySetLinearVel(body, velocity[0], velocity[1], velocity[2]);
}

// 8266F9F8  physics/phys_ode.cpp:1716  Store 14024C960
void Phys_ObjGetVelocity(dxBody *body, vec3_t velocity)
{
	Copy3(lib_ode_dBodyGetLinearVel(body), velocity);
}

// 8266FA78  physics/phys_ode.cpp:1731  Store 14024C720
void Phys_ObjGetPosition(dxBody *body, vec3_t origin, vec3_t axis[3])
{
	const float *center = lib_ode_dBodyGetPosition(body);
	Phys_ObjGetRotation(body, axis);
	Copy3(center, origin);
	Phys_ObjGetPositionFromCenterOfMass(body, axis, origin, origin);
}

// 8266FB10  physics/phys_ode.cpp:1751  Store 14024C1E0
void Phys_ObjGetCenterOfMass(dxBody *body, vec3_t center)
{
	Copy3(lib_ode_dBodyGetPosition(body), center);
}

// 8266FB90  physics/phys_ode.cpp:1786  Store 14024BB50
void Phys_ObjAddRelativeTorque(dxBody *body, const vec3_t torque)
{
	lib_ode_dBodyAddRelTorque(body, torque[0], torque[1], torque[2]);
}

// 8266FC08  physics/phys_ode.cpp:1797  Store 14024B4F0
void Phys_ObjAddForce(dxBody *body, const vec3_t point, const vec3_t force)
{
	lib_ode_dBodyAddForceAtPos(body, force[0], force[1], force[2], point[0], point[1], point[2]);
	lib_ode_dBodyEnable(body);
}

// 8266FC80  physics/phys_ode.cpp:1810  Store 14024BAD0
void Phys_ObjAddImpulse(PhysWorld world, dxBody *body, const vec3_t point, const vec3_t impulse)
{
	float scale = 1000.0f / (float)g_phys_msecStep[world];
	vec3_t force = {scale * impulse[0], scale * impulse[1], scale * impulse[2]};
	Phys_ObjAddForce(body, point, force);
}

// 826701C8  physics/phys_ode.cpp:2046  Store 14024C330
float Phys_ObjGetEffectiveInverseMassAtPoint(dxBody *body, const vec3_t point, const vec3_t normal)
{
	const float *center = lib_ode_dBodyGetPosition(body);
	vec3_t r = {point[0] - center[0], point[1] - center[1], point[2] - center[2]};
	vec3_t moment = {
		r[1] * normal[2] - r[2] * normal[1],
		r[2] * normal[0] - normal[2] * r[0],
		normal[1] * r[0] - r[1] * normal[0],
	};
	vec3_t axis[3], local, invI[3], response;
	Phys_ObjGetRotation(body, axis);
	Vec3Rotate(moment, axis, local);
	Phys_OdeMatrix3ToAxis(body->invI, invI);
	Vec3RotateTranspose(local, invI, response);
	float invMomentOfInertia = fabsf(response[1] * local[1] + response[0] * local[0] + response[2] * local[2]);
	return invMomentOfInertia + body->invMass;
}

static inline bool Phys_UsesSoftContacts(dxBody *body1, dxBody *body2)
{
	return (body1 && ODE_BodyGetSoftContactsFlag(body1)) || (body2 && ODE_BodyGetSoftContactsFlag(body2));
}

// 826704C8  physics/phys_ode.cpp:2136  Store 14024A0C0
float Phys_GetContactCFM(unsigned int worldIndex, float timeStep, dxBody *body1, dxBody *body2)
{
	const PhysWorldData &data = physGlob.worldData[worldIndex];
	float cfm;
	if (worldIndex == PHYS_WORLD_RAGDOLL)
		cfm = data.constraintForceMixingRagdoll;
	else if (worldIndex == PHYS_WORLD_VEHICLE)
		cfm = Phys_UsesSoftContacts(body1, body2) ? data.constraintForceMixingVehicleSoft : data.constraintForceMixingVehicle;
	else
		cfm = data.constraintForceMixing;
	return cfm * timeStep;
}

// 826705D8  physics/phys_ode.cpp:2162  Store 14024A170
float Phys_GetContactERP(unsigned int worldIndex, float timeStep, dxBody *body1, dxBody *body2)
{
	const PhysWorldData &data = physGlob.worldData[worldIndex];
	if (worldIndex == PHYS_WORLD_RAGDOLL)
		return data.errorReductionRagdoll;
	if (worldIndex != PHYS_WORLD_VEHICLE)
		return data.errorReduction;

	float erp = Phys_UsesSoftContacts(body1, body2) ? data.errorReductionVehicleSoft : data.errorReductionVehicle;
	return erp * timeStep * 20.0f;
}

// 82671C08  physics/phys_ode.cpp:2913  Store 14024A260
void Phys_GetGravityAccel(PhysWorld world, vec3_t accel)
{
	const vec_t *direction = physGlob.worldData[world].gravityDirection;
	float gravity = -(world == PHYS_WORLD_RAGDOLL ? phys_gravity_ragdoll : phys_gravity)->current.value;
	for (int i = 0; i < 3; ++i)
		accel[i] = gravity * direction[i];
}

// 82673C28  physics/phys_ode.cpp:4100  Store 14024C500
void Phys_ObjGetInterpolatedState(PhysWorld world, dxBody *body, vec3_t origin, vec4_t quat)
{
	float fraction = physGlob.worldData[world].timeNowLerpFrac;
	const PhysObjUserData *data = lib_ode_dBodyGetData(body);
	vec3_t previousOrigin, currentOrigin, previousAxis[3], currentAxis[3];
	Phys_ObjGetPositionFromCenterOfMass(body, data->savedRot, data->savedPos, previousOrigin);
	AxisCopy(data->savedRot, previousAxis);
	Phys_ObjGetPosition(body, currentOrigin, currentAxis);
	for (int i = 0; i < 3; ++i)
		origin[i] = (currentOrigin[i] - previousOrigin[i]) * fraction + previousOrigin[i];

	vec4_t from, to;
	AxisToQuat(previousAxis, from);
	AxisToQuat(currentAxis, to);
	QuatLerp(from, to, fraction, quat);
	Vec4Normalize(quat);
}

// 82673EB8  physics/phys_ode.cpp:4150  Store 14024CE00
void Phys_ObjSetFriction(dxBody *body, float friction)
{
	lib_ode_dBodyGetData(body)->friction = friction;
}

// 82674028  physics/phys_ode.cpp:4180  Store 14024C990
bool Phys_ObjIsAsleep(dxBody *body)
{
	return !lib_ode_dBodyIsEnabled(body);
}

// 82674568  physics/phys_ode.cpp:4308  Store 14024C940
unsigned int Phys_ObjGetSaveIndex(dxBody *body)
{
	unsigned int index = 0;
	for (dxBody *p = body->world->firstbody; p && p != body; p = p->next)
		++index;
	return index;
}

// 82674AE8  physics/phys_ode.cpp:4618  Store 14024E440
void Phys_SetCollisionCallback(PhysWorld world, void (*callback)())
{
	physGlob.worldData[world].collisionCallback = callback;
}

// 82674BD8  physics/phys_ode.cpp:4632  Store 14024E520
void Phys_SetImpactCallback(PhysWorld world, void (*callback)(int, const vec3_t, float, bool))
{
	physGlob.worldData[world].impactCallback = callback;
}

// 82674E60  physics/phys_ode.cpp:4679  Store 140248180
void Phys_AddJitterRegion(PhysWorld world, const vec3_t origin, float innerRadius, float outerRadius,
                          float minDisplacement, float maxDisplacement)
{
	PhysWorldData &data = physGlob.worldData[world];
	// Subsequent requests overwrite the last slot after the fifth region.
	int index = data.numJitterRegions < 5 ? data.numJitterRegions++ : 4;
	Jitter &jitter = data.jitterRegions[index];
	Copy3(origin, jitter.origin);
	jitter.innerRadius = innerRadius;
	jitter.outerRadius = outerRadius;
	jitter.innerRadiusSq = innerRadius * innerRadius;
	jitter.outerRadiusSq = outerRadius * outerRadius;
	jitter.minDisplacement = minDisplacement;
	jitter.maxDisplacement = maxDisplacement;

	for (dxBody *body = physGlob.world[world].firstbody; body; body = body->next)
	{
		const float *position = lib_ode_dBodyGetPosition(body);
		float x = position[0] - origin[0];
		float y = position[1] - origin[1];
		if (y * y + x * x <= jitter.outerRadiusSq)
			lib_ode_dBodyEnable(body);
	}
}

// 82674FD0  physics/phys_ode.cpp:4720  Store 14024CDD0
void Phys_ObjSetContactCentroid(dxBody *body, const vec3_t centroid)
{
	Copy3(centroid, lib_ode_dBodyGetData(body)->contactCentroid);
}

// 82675148  physics/phys_ode.cpp:4749  Store 14024E540
void Phys_SetWorldClipMask(PhysWorld world, int mask)
{
	physGlob.worldData[world].clipMask = mask;
}

// 826751C0  physics/phys_ode.cpp:4756  Store 14024A440
int Phys_GetWorldClipMask(PhysWorld world)
{
	return physGlob.worldData[world].clipMask;
}

// 826759F0  physics/phys_ode.cpp:4973  Store 14024CC00
void Phys_ObjSetAutoDisableFaster(dxBody *body)
{
	lib_ode_dBodySetAutoDisableLinearThreshold(body, phys_autoDisableFastLinear->current.value);
	lib_ode_dBodySetAutoDisableAngularThreshold(body, phys_autoDisableFastAngular->current.value * 0.017453292f);
	lib_ode_dBodySetAutoDisableTime(body, phys_autoDisableFastTime->current.value);
}

// 82675AA8  physics/phys_ode.cpp:4987  Store 14024CC50
void Phys_ObjSetBreaksGlass(dxBody *body)
{
	ODE_BodySetBreaksGlass(body, true);
}

// 82675AB0  physics/phys_ode.cpp:4993  Store 14024BF20
void Phys_ObjClearAutoDisable(dxBody *body)
{
	lib_ode_dBodySetAutoDisableFlag(body, 0);
}
