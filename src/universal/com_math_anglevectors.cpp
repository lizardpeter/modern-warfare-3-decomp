// The Store build evaluates sin and cos in double, rounds to float, then forms the axis.
#include <math.h>

#include "universal/com_math.h"

#define DEG2RAD (M_PI / 180.0f)

// 825DFEB0  universal/com_math_anglevectors.cpp:12  Store 14030BC10
void AngleVectors(const vec3_t angles, vec3_t forward, vec3_t right, vec3_t up)
{
	float yaw = angles[YAW] * DEG2RAD;
	float sy = (float)sin(yaw), cy = (float)cos(yaw);
	float pitch = angles[PITCH] * DEG2RAD;
	float sp = (float)sin(pitch), cp = (float)cos(pitch);
	if (forward)
	{
		forward[0] = cp * cy;
		forward[1] = cp * sy;
		forward[2] = -sp;
	}
	if (right || up)
	{
		float roll = angles[ROLL] * DEG2RAD;
		float sr = (float)sin(roll), cr = (float)cos(roll);
		if (right)
		{
			right[0] = -cr * -sy - sr * sp * cy;
			right[1] = -cr * cy - sr * sp * sy;
			right[2] = -sr * cp;
		}
		if (up)
		{
			up[0] = cr * sp * cy - -sy * sr;
			up[1] = cr * sp * sy - sr * cy;
			up[2] = cr * cp;
		}
	}
}

// 825DFFE8  universal/com_math_anglevectors.cpp:106  Store 14030BE00
void AnglesToAxis(const vec3_t angles, vec3_t axis[3])
{
	vec3_t radians = { angles[PITCH] * DEG2RAD, angles[YAW] * DEG2RAD, angles[ROLL] * DEG2RAD };
	RadianToAxis(radians, axis);
}

// 825E01A0  universal/com_math_anglevectors.cpp:119  Store 14030C170
void RadianToAxis(const vec3_t angles, vec3_t axis[3])
{
	float sy = (float)sin(angles[YAW]), cy = (float)cos(angles[YAW]);
	float sp = (float)sin(angles[PITCH]), cp = (float)cos(angles[PITCH]);
	float sr = (float)sin(angles[ROLL]), cr = (float)cos(angles[ROLL]);
	axis[0][0] = cp * cy;
	axis[0][1] = cp * sy;
	axis[0][2] = -sp;
	axis[1][0] = sr * sp * cy - cr * sy;
	axis[1][1] = sr * sp * sy + cr * cy;
	axis[1][2] = sr * cp;
	axis[2][0] = cr * sp * cy - -sy * sr;
	axis[2][1] = cr * sp * sy - sr * cy;
	axis[2][2] = cr * cp;
}

// 825E0348  universal/com_math_anglevectors.cpp:139  Store 14030C300
vec_t Vec4Normalize(vec4_t v)
{
	float length = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2] + v[3] * v[3]);
	if (length != 0.0f)
	{
		float ilength = 1.0f / length;
		for (int i = 0; i < 4; ++i)
			v[i] = ilength * v[i];
	}
	return length;
}

// 825E03B0  universal/com_math_anglevectors.cpp:174  Store 14030BFB0
void AnglesToQuat(const vec3_t angles, vec4_t quat)
{
	vec3_t axis[3];
	AnglesToAxis(angles, axis);
	AxisToQuat(axis, quat);
}
