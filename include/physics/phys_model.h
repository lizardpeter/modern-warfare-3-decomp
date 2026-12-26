// physics/phys_ode.cpp: bounds and centers from collision models.
#pragma once

#include "universal/com_math.h"

struct DObj;
struct PhysCollmap;

void Phys_GetCenterOfMassFromDObj(const DObj *obj, vec3_t center);
void Phys_GetTunnelTraceOffsetFromCollmap(const PhysCollmap *collmap, vec3_t offset, vec3_t halfSize);
void Phys_GetTunnelTraceOffsetFromDObj(const DObj *obj, vec3_t offset, vec3_t halfSize);
