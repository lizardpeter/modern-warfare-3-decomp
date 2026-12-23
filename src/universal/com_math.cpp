// universal/com_math.cpp: angles from vectors, angle arithmetic, small vector and axis helpers.
//
// Each function: the reference VA (iw5mp_xenon) and original line from its PDB, then the Store VA (iw5mp_ship,
// records/names.tsv). Float arithmetic is written as the Store build performs it, which differs from the Xbox
// build's: the Store keeps AngleDelta and friends in float where the Xbox code widens to double, and adds 0 or 360
// without a branch (so -0.0 comes back +0.0), as /fp:fast code does. The tests compare results bit for bit.
#define IW5_ASSERT_FILE "c:\\trees\\iw5build4-iw\\iw5\\code_source\\src\\universal\\com_math.cpp"
#include <iw5_assert.h>
#include <math.h>

#include "universal/com_math.h"

// atan2 results are scaled in double by this float (57.2957763671875) and rounded to float once
#define RAD2DEG (180.0f / M_PI)

// 825D8600  universal/com_math.cpp:584  Store 1403075C0
signed char ClampChar(const int i)
{
	if (i < -128)
		return -128;
	if (i > 127)
		return 127;
	return (signed char)i;
}

// 825D8AB8  universal/com_math.cpp:813  Store 14030B160
vec_t Vec2Normalize(vec2_t v)
{
	float length;
	float ilength;

	length = sqrtf(v[0] * v[0] + v[1] * v[1]);
	ilength = 1.0f / (-length >= 0.0f ? 1.0f : length);  // I_fsel(-length, 1.0f, length): a NaN length divides
	v[0] = v[0] * ilength;
	v[1] = v[1] * ilength;
	return length;
}

// 825D8F08  universal/com_math.cpp:946  Store 14030BBA0
float vectoyaw(const vec2_t vec)
{
	float yaw;

	if (vec[YAW] == 0.0f && vec[PITCH] == 0.0f)
		return 0.0f;

	yaw = (float)(atan2(vec[YAW], vec[PITCH]) * RAD2DEG);
	return yaw + (yaw < 0.0f ? 360.0f : 0.0f);
}

// 825D8F90  universal/com_math.cpp:969  Store 14030BB60
float vectosignedyaw(const vec2_t vec)
{
	float yaw;

	if (vec[YAW] == 0.0f && vec[PITCH] == 0.0f)
		return 0.0f;

	yaw = (float)(atan2(vec[YAW], vec[PITCH]) * RAD2DEG);
	iassert_at(980, yaw >= -180);
	iassert_at(981, yaw <= 180);
	return yaw;
}

// 825D9070  universal/com_math.cpp:994  Store 14030B8D0
float vectopitch(const vec3_t vec)
{
	float forward;
	float pitch;

	if (vec[YAW] == 0.0f && vec[PITCH] == 0.0f)
		return -vec[2] < 0.0f ? 270.0f : 90.0f;

	forward = sqrtf(vec[0] * vec[0] + vec[1] * vec[1]);
	pitch = (float)(atan2(vec[2], forward) * -RAD2DEG);
	return pitch + (pitch < 0.0f ? 360.0f : 0.0f);
}

// 825D9120  universal/com_math.cpp:1019  Store 14030BAB0
float vectosignedpitch(const vec3_t vec)
{
	float forward;

	if (vec[YAW] == 0.0f && vec[PITCH] == 0.0f)
		return -vec[2] < 0.0f ? -90.0f : 90.0f;

	forward = sqrtf(vec[0] * vec[0] + vec[1] * vec[1]);
	return (float)(atan2(vec[2], forward) * -RAD2DEG);
}

// 825D91B8  universal/com_math.cpp:1043  Store 14030B780
void vectoangles(const vec3_t vec, vec3_t angles)
{
	float forward;
	float yaw;
	float pitch;

	if (vec[YAW] == 0.0f && vec[PITCH] == 0.0f)
	{
		yaw = 0.0f;
		pitch = -vec[2] < 0.0f ? 270.0f : 90.0f;
	}
	else
	{
		yaw = (float)(atan2(vec[YAW], vec[PITCH]) * RAD2DEG);
		yaw = yaw + (yaw < 0.0f ? 360.0f : 0.0f);
		forward = sqrtf(vec[0] * vec[0] + vec[1] * vec[1]);
		pitch = (float)(atan2(vec[2], forward) * -RAD2DEG);
		pitch = pitch + (pitch < 0.0f ? 360.0f : 0.0f);
	}
	angles[YAW] = yaw;
	angles[PITCH] = pitch;
	angles[ROLL] = 0.0f;
}

// 825D92B0  universal/com_math.cpp:1083  Store 14030B9A0
void vectosignedangles(const vec3_t vec, vec3_t angles)
{
	float forward;
	float yaw;
	float pitch;

	if (vec[YAW] == 0.0f && vec[PITCH] == 0.0f)
	{
		yaw = 0.0f;
		pitch = -vec[2] < 0.0f ? -90.0f : 90.0f;
	}
	else
	{
		yaw = (float)(atan2(vec[YAW], vec[PITCH]) * RAD2DEG);
		forward = sqrtf(vec[0] * vec[0] + vec[1] * vec[1]);
		pitch = (float)(atan2(vec[2], forward) * -RAD2DEG);
	}
	angles[YAW] = yaw;
	angles[PITCH] = pitch;
	angles[ROLL] = 0.0f;
}

// 825DC790  universal/com_math.cpp:2540  Store 140306CB0
void AnglesSubtract(const vec3_t v1, const vec3_t v2, vec3_t v3)
{
	float a;

	a = (v1[0] - v2[0]) * (1.0f / 360.0f);
	v3[0] = (a - (float)floor(a + 0.5f)) * 360.0f;
	a = (v1[1] - v2[1]) * (1.0f / 360.0f);
	v3[1] = (a - (float)floor(a + 0.5f)) * 360.0f;
	a = (v1[2] - v2[2]) * (1.0f / 360.0f);
	v3[2] = (a - (float)floor(a + 0.5f)) * 360.0f;
}

// 825DC850  universal/com_math.cpp:2555  Store 140306C50
float AngleNormalize360(float angle)
{
	float scaledAngle;
	float result;
	float wrapped;

	scaledAngle = angle * (1.0f / 360.0f);
	result = (scaledAngle - (float)floor(scaledAngle)) * 360.0f;
	wrapped = result - 360.0f;  // the float rounding of a tiny negative angle can give exactly 360
	return wrapped < 0.0f ? result : wrapped;
}

// 825DC8A8  universal/com_math.cpp:2575  Store 140306C00
float AngleDelta(float angle1, float angle2)
{
	float a;

	a = (angle1 - angle2) * (1.0f / 360.0f);
	return (a - (float)floor(a + 0.5f)) * 360.0f;
}

// 825DC928  universal/com_math.cpp:2591  Store 140306B30
void AddPointToBounds2D(const vec2_t v, vec2_t mins, vec2_t maxs)
{
	if (v[0] < mins[0])
		mins[0] = v[0];
	if (v[0] > maxs[0])
		maxs[0] = v[0];
	if (v[1] < mins[1])
		mins[1] = v[1];
	if (v[1] > maxs[1])
		maxs[1] = v[1];
}

// 825DCB68  universal/com_math.cpp:2658  Store 140306DA0
void AxisClear(vec3_t axis[3])
{
	axis[0][0] = 1.0f;
	axis[0][1] = 0.0f;
	axis[0][2] = 0.0f;
	axis[1][0] = 0.0f;
	axis[1][1] = 1.0f;
	axis[1][2] = 0.0f;
	axis[2][0] = 0.0f;
	axis[2][1] = 0.0f;
	axis[2][2] = 1.0f;
}

// 825DCBA0  universal/com_math.cpp:2677  Store 140306DD0
void AxisCopy(const vec3_t in[3], vec3_t out[3])
{
	out[0][0] = in[0][0];
	out[0][1] = in[0][1];
	out[0][2] = in[0][2];
	out[1][0] = in[1][0];
	out[1][1] = in[1][1];
	out[1][2] = in[1][2];
	out[2][0] = in[2][0];
	out[2][1] = in[2][1];
	out[2][2] = in[2][2];
}

// Store 1403093D0  universal/com_math.cpp
void MatrixMultiply44(const float in1[4][4], const float in2[4][4], float out[4][4])
{
	for (int row = 0; row < 4; ++row)
	{
		for (int column = 0; column < 4; ++column)
			out[row][column] = in1[row][0] * in2[0][column] + in1[row][1] * in2[1][column] + in1[row][2] * in2[2][column]
				+ in1[row][3] * in2[3][column];
	}
}

// Store 140309AB0  universal/com_math.cpp
void MatrixTransformVector44(const float vec[4], const float mat[4][4], float out[4])
{
	for (int column = 0; column < 4; ++column)
		out[column] = vec[0] * mat[0][column] + vec[1] * mat[1][column] + vec[2] * mat[2][column] + vec[3] * mat[3][column];
}

// Store 140309BA0  universal/com_math.cpp
void MatrixTranspose44(const float in[4][4], float out[4][4])
{
	for (int row = 0; row < 4; ++row)
	{
		for (int column = 0; column < 4; ++column)
			out[row][column] = in[column][row];
	}
}

// Store 140308600  universal/com_math.cpp:1768
// By cofactors over the determinant (pRC_rc is in[R][C] * in[r][c]); a singular matrix gives infinities and NaNs.
void MatrixInverse44(const float in[4][4], float out[4][4])
{
	float p12_33 = in[3][3] * in[1][2];
	float p13_32 = in[3][2] * in[1][3];
	float p12_23 = in[1][2] * in[2][3];
	float p13_22 = in[1][3] * in[2][2];
	float p22_33 = in[3][3] * in[2][2];
	float p23_32 = in[3][2] * in[2][3];
	float p02_33 = in[3][3] * in[0][2];
	float p02_23 = in[2][3] * in[0][2];
	float p03_22 = in[0][3] * in[2][2];
	float p03_32 = in[3][2] * in[0][3];
	float p02_13 = in[1][3] * in[0][2];
	float p03_12 = in[1][2] * in[0][3];
	float cof0 = (in[2][1] * p13_32 + p22_33 * in[1][1] + p12_23 * in[3][1])
		- (in[2][1] * p12_33 + p23_32 * in[1][1] + p13_22 * in[3][1]);
	float cof1 = (in[2][1] * p02_33 + p23_32 * in[0][1] + p03_22 * in[3][1])
		- (in[2][1] * p03_32 + p22_33 * in[0][1] + p02_23 * in[3][1]);
	float cof2 = (in[1][1] * p03_32 + p12_33 * in[0][1] + p02_13 * in[3][1])
		- (in[1][1] * p02_33 + in[0][1] * p13_32 + p03_12 * in[3][1]);
	float cof3 = (p02_23 * in[1][1] + p13_22 * in[0][1] + in[2][1] * p03_12)
		- (p03_22 * in[1][1] + p12_23 * in[0][1] + in[2][1] * p02_13);
	out[1][0] = (p12_33 * in[2][0] + in[1][0] * p23_32 + p13_22 * in[3][0])
		- (in[1][0] * p22_33 + in[2][0] * p13_32 + p12_23 * in[3][0]);
	out[1][1] = (in[2][0] * p03_32 + in[0][0] * p22_33 + p02_23 * in[3][0])
		- (in[2][0] * p02_33 + in[0][0] * p23_32 + p03_22 * in[3][0]);
	float p10_31 = in[1][0] * in[3][1];
	float p10_21 = in[2][1] * in[1][0];
	out[1][2] = (in[1][0] * p02_33 + in[0][0] * p13_32 + p03_12 * in[3][0])
		- (in[1][0] * p03_32 + in[0][0] * p12_33 + p02_13 * in[3][0]);
	float p20_31 = in[3][1] * in[2][0];
	float p21_30 = in[2][1] * in[3][0];
	float p00_31 = in[0][0] * in[3][1];
	float p11_30 = in[1][1] * in[3][0];
	out[1][3] = (p03_22 * in[1][0] + p12_23 * in[0][0] + p02_13 * in[2][0])
		- (in[1][0] * p02_23 + in[0][0] * p13_22 + p03_12 * in[2][0]);
	float p11_20 = in[1][1] * in[2][0];
	float p00_21 = in[2][1] * in[0][0];
	float p01_20 = in[0][1] * in[2][0];
	float p01_30 = in[0][1] * in[3][0];
	float p01_10 = in[1][0] * in[0][1];
	float p00_11 = in[0][0] * in[1][1];
	out[2][0] = (in[1][3] * p20_31 + in[2][3] * p11_30 + in[3][3] * p10_21)
		- (in[1][3] * p21_30 + p10_31 * in[2][3] + in[3][3] * p11_20);
	out[2][1] = (in[2][3] * p00_31 + in[0][3] * p21_30 + in[3][3] * p01_20)
		- (in[2][3] * p01_30 + in[0][3] * p20_31 + in[3][3] * p00_21);
	out[2][2] = (in[1][3] * p01_30 + p10_31 * in[0][3] + in[3][3] * p00_11)
		- (in[0][3] * p11_30 + in[1][3] * p00_31 + in[3][3] * p01_10);
	out[2][3] = (in[0][3] * p11_20 + p00_21 * in[1][3] + p01_10 * in[2][3])
		- (in[1][3] * p01_20 + p10_21 * in[0][3] + in[2][3] * p00_11);
	out[3][0] = (in[3][2] * p11_20 + p10_31 * in[2][2] + in[1][2] * p21_30)
		- (in[1][2] * p20_31 + p10_21 * in[3][2] + p11_30 * in[2][2]);
	out[3][1] = (in[0][2] * p20_31 + p00_21 * in[3][2] + p01_30 * in[2][2])
		- (in[3][2] * p01_20 + p00_31 * in[2][2] + in[0][2] * p21_30);
	out[3][2] = (in[1][2] * p00_31 + p01_10 * in[3][2] + in[0][2] * p11_30)
		- (in[3][2] * p00_11 + p10_31 * in[0][2] + in[1][2] * p01_30);
	out[3][3] = (p00_11 * in[2][2] + p10_21 * in[0][2] + in[1][2] * p01_20)
		- (p01_10 * in[2][2] + p00_21 * in[1][2] + in[0][2] * p11_20);
	float invDet = 1.0f / (in[1][0] * cof1 + in[0][0] * cof0 + in[2][0] * cof2 + cof3 * in[3][0]);
	out[0][0] = invDet * cof0;
	out[0][1] = invDet * cof1;
	out[0][2] = invDet * cof2;
	out[0][3] = invDet * cof3;
	out[1][0] = invDet * out[1][0];
	out[1][1] = invDet * out[1][1];
	out[1][2] = invDet * out[1][2];
	out[1][3] = invDet * out[1][3];
	out[2][0] = invDet * out[2][0];
	out[2][1] = invDet * out[2][1];
	out[2][2] = invDet * out[2][2];
	out[2][3] = invDet * out[2][3];
	out[3][0] = invDet * out[3][0];
	out[3][1] = invDet * out[3][1];
	out[3][2] = invDet * out[3][2];
	out[3][3] = invDet * out[3][3];
}

// Store 140309980  universal/com_math.cpp
// A placement as a matrix: the scaled axes, then the origin.
void MatrixSet44(float out[4][4], const vec3_t origin, const vec3_t axis[3], float scale)
{
	for (int row = 0; row < 3; ++row)
	{
		out[row][0] = scale * axis[row][0];
		out[row][1] = scale * axis[row][1];
		out[row][2] = scale * axis[row][2];
		out[row][3] = 0.0f;
	}
	out[3][0] = origin[0];
	out[3][1] = origin[1];
	out[3][2] = origin[2];
	out[3][3] = 1.0f;
}
