// physics/phys_ode.cpp: Store body IDs are pointers to ODE bodies.
#pragma once

#include "universal/com_math.h"

struct dxBody;
struct PhysWorldData;

enum PhysWorld
{
	PHYS_WORLD_DYNENT = 0,
	PHYS_WORLD_FX = 1,
	PHYS_WORLD_RAGDOLL = 2,
	PHYS_WORLD_VEHICLE = 3,
	PHYS_WORLD_WEAPON_AND_SCRIPT = 4,
	PHYS_WORLD_COUNT = 5,
};

PhysWorldData *Phys_GetWorldData(unsigned int worldIndex);
void Phys_ObjGetRotation(dxBody *body, vec3_t axis[3]);
void Phys_ObjGetPositionFromCenterOfMass(dxBody *body, const vec3_t axis[3], const vec3_t center, vec3_t origin);
void Phys_ObjGetCenterOfMassFromObjOrigin(dxBody *body, const vec3_t origin, vec3_t center);
void Phys_ObjUpdateTunnelTracePos(dxBody *body, const vec3_t center, const vec3_t axis[3]);
void Phys_AdjustForNewCenterOfMass(dxBody *body, const vec3_t centerOfMass, bool keepPosition);
void Phys_ObjSetOrientation(dxBody *body, const vec3_t origin, const vec3_t axis[3]);
void Phys_ObjGetAngularVelocityRaw(dxBody *body, vec3_t velocity);
void Phys_ObjSetAngularVelocity(dxBody *body, const vec3_t velocity);
void Phys_ObjSetAngularVelocityRaw(dxBody *body, const vec3_t velocity);
void Phys_ObjSetVelocity(dxBody *body, const vec3_t velocity);
void Phys_ObjGetVelocity(dxBody *body, vec3_t velocity);
void Phys_ObjGetPosition(dxBody *body, vec3_t origin, vec3_t axis[3]);
void Phys_ObjGetCenterOfMass(dxBody *body, vec3_t center);
void Phys_ObjAddRelativeTorque(dxBody *body, const vec3_t torque);
void Phys_ObjAddForce(dxBody *body, const vec3_t point, const vec3_t force);
void Phys_ObjAddImpulse(PhysWorld world, dxBody *body, const vec3_t point, const vec3_t impulse);
float Phys_ObjGetEffectiveInverseMassAtPoint(dxBody *body, const vec3_t point, const vec3_t normal);
float Phys_GetContactCFM(unsigned int worldIndex, float timeStep, dxBody *body1, dxBody *body2);
float Phys_GetContactERP(unsigned int worldIndex, float timeStep, dxBody *body1, dxBody *body2);
void Phys_GetGravityAccel(PhysWorld world, vec3_t accel);
void Phys_ObjGetInterpolatedState(PhysWorld world, dxBody *body, vec3_t origin, vec4_t quat);
void Phys_ObjSetFriction(dxBody *body, float friction);
bool Phys_ObjIsAsleep(dxBody *body);
unsigned int Phys_ObjGetSaveIndex(dxBody *body);
void Phys_SetCollisionCallback(PhysWorld world, void (*callback)());
void Phys_SetImpactCallback(PhysWorld world, void (*callback)(int, const vec3_t, float, bool));
void Phys_AddJitterRegion(PhysWorld world, const vec3_t origin, float innerRadius, float outerRadius,
                          float minDisplacement, float maxDisplacement);
void Phys_ObjSetContactCentroid(dxBody *body, const vec3_t centroid);
void Phys_SetWorldClipMask(PhysWorld world, int mask);
int Phys_GetWorldClipMask(PhysWorld world);
void Phys_ObjSetAutoDisableFaster(dxBody *body);
void Phys_ObjSetBreaksGlass(dxBody *body);
void Phys_ObjClearAutoDisable(dxBody *body);
