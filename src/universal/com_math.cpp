// universal/com_math.cpp: angles from vectors, angle arithmetic, small vector and axis helpers.
//
// Each function: the reference VA (iw5mp_xenon) and original line from its PDB, then the Store VA (iw5mp_ship,
// records/names.tsv). Float arithmetic is written as the Store build performs it, which differs from the Xbox
// build's: the Store keeps AngleDelta and friends in float where the Xbox code widens to double, and adds 0 or 360
// without a branch (so -0.0 comes back +0.0), as /fp:fast code does. The tests compare results bit for bit.
#define IW5_ASSERT_FILE "c:\\trees\\iw5build4-iw\\iw5\\code_source\\src\\universal\\com_math.cpp"
#include <iw5_assert.h>
#define IW5_SOURCE "universal/com_math.cpp"
#include <iw5_static.h>
#include <math.h>
#include <stdlib.h>

#include "universal/com_math.h"

// atan2 results are scaled in double by this float (57.2957763671875) and rounded to float once
#define RAD2DEG (180.0f / M_PI)

#define DEG2RAD (M_PI / 180.0f)

IW5_STATIC unsigned int holdrand IW5_AT("", "holdrand") IW5_INIT(= 0x89ABCDEFu);
IW5_GLOBAL vec3_t bytedirs[162];

// Store 140026030. Descriptive name: the Store factors this out of several callers,
// including PerpendicularVector. The reference inlines the normalization there.
vec_t Vec3Normalize(vec3_t v)
{
	float length = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	float ilength = 1.0f / (-length >= 0.0f ? 1.0f : length);
	for (int i = 0; i < 3; ++i)
		v[i] *= ilength;
	return length;
}

// 825D7A50  universal/com_math.cpp:192  Store 14030B760
float random()
{
	return rand() * (1.0f / 32768.0f);
}

// 825D7A90  universal/com_math.cpp:198  Store 14030B6C0
float crandom()
{
	return random() * 2.0f - 1.0f;
}

// 825D7C08  universal/com_math.cpp:227  Store 14030A8B0
int RandWithSeed(int *seed)
{
	// The multiply wraps, then signed division truncates negative seeds toward zero.
	*seed = (int)((unsigned int)*seed * 1103515245u + 12345u);
	return (*seed / 65536) & 0x7fff;
}

// 825D80F8  universal/com_math.cpp:410  Store 1403082F0
float LinearTrack(float target, float current, float rate, float deltaTime)
{
	float diff = target - current;
	float step = (diff > 0.0f ? rate : -rate) * deltaTime;
	if (fabsf(diff) > 0.001f && !(fabsf(step) > fabsf(diff)))
		return step + current;
	return target;
}

// 825D8140  universal/com_math.cpp:438  Store 140308370
float LinearTrackAngle(float target, float current, float rate, float deltaTime)
{
	while (target - current > 180.0f)
		target -= 360.0f;
	while (target - current < -180.0f)
		target += 360.0f;

	float turns = LinearTrack(target, current, rate, deltaTime) * (1.0f / 360.0f);
	return (turns - (float)floor(turns + 0.5f)) * 360.0f;
}

// 825D8220  universal/com_math.cpp:458  Store 140307F50
float DiffTrack(float target, float current, float rate, float deltaTime)
{
	float diff = target - current;
	float step = diff * rate * deltaTime;
	// The overshoot branch tests "above", so an unordered step still goes through.
	if (fabsf(diff) > 0.001f && !(fabsf(step) > fabsf(diff)))
		return step + current;
	return target;
}

// 825D8258  universal/com_math.cpp:482  Store 140307FB0
float DiffTrackAngle(float target, float current, float rate, float deltaTime)
{
	while (target - current > 180.0f)
		target -= 360.0f;
	while (target - current < -180.0f)
		target += 360.0f;

	float turns = DiffTrack(target, current, rate, deltaTime) * (1.0f / 360.0f);
	return (turns - (float)floor(turns + 0.5f)) * 360.0f;
}

// 825D8328  universal/com_math.cpp:497  Store 140308220
float GraphGetValueFromFraction(int knotCount, const vec2_t *knots, float fraction)
{
	iassert_at(502, knots);
	iassertvalue_at(503, knotCount >= 2, knotCount);
	for (int i = 1; i < knotCount; ++i)
	{
		if (fraction <= knots[i][0])
		{
			float adjustedFrac = (fraction - knots[i - 1][0]) / (knots[i][0] - knots[i - 1][0]);
			return adjustedFrac * (knots[i][1] - knots[i - 1][1]) + knots[i - 1][1];
		}
	}
	return -1.0f;
}

// 825D85B8  universal/com_math.cpp:559  Store 14030A300
float Q_acos(float value)
{
	float angle = (float)acos(value);
	if (angle > M_PI || angle < -M_PI)
		return M_PI;
	return angle;
}

// 825D8600  universal/com_math.cpp:584  Store 1403075C0
signed char ClampChar(const int i)
{
	if (i < -128)
		return -128;
	if (i > 127)
		return 127;
	return (signed char)i;
}

// 825D8650  universal/com_math.cpp:619  Store 1403080B0
unsigned char DirToByte(const vec3_t dir)
{
	if (!dir)
		return 0;

	float bestDot = 0.0f;
	unsigned char best = 0;
	for (unsigned char i = 0; i < 162; ++i)
	{
		float dot = dir[1] * bytedirs[i][1] + dir[0] * bytedirs[i][0] + dir[2] * bytedirs[i][2];
		if (dot > bestDot)
		{
			bestDot = dot;
			best = i;
		}
	}
	return best;
}

// 825D86D8  universal/com_math.cpp:648  Store 140307560
void ByteToDir(int b, vec3_t dir)
{
	if ((unsigned int)b >= 162)
	{
		dir[0] = dir[1] = dir[2] = 0.0f;
		return;
	}
	for (int i = 0; i < 3; ++i)
		dir[i] = bytedirs[b][i];
}

// 825D8740  universal/com_math.cpp:660  Store 14030B440
int VecNCompareCustomEpsilon(const float *a, const float *b, float epsilon, int count)
{
	for (int i = 0; i < count; ++i)
	{
		float delta = a[i] - b[i];
		if (delta * delta > epsilon * epsilon)
			return 0;
	}
	return 1;
}

// 825D8840  universal/com_math.cpp:704  Store 14030B100
float Vec2Distance(const vec2_t v1, const vec2_t v2)
{
	return sqrtf(Vec2DistanceSq(v1, v2));
}

// 825D8868  universal/com_math.cpp:718  Store 14030B140
float Vec2DistanceSq(const vec2_t v1, const vec2_t v2)
{
	float x = v2[0] - v1[0];
	float y = v2[1] - v1[1];
	return y * y + x * x;
}

// 825D89D0  universal/com_math.cpp:761  Store 14030B330
void Vec3ProjectionCoords(const vec3_t dir, int *i, int *j)
{
	float x2 = dir[0] * dir[0];
	float y2 = dir[1] * dir[1];
	float z2 = dir[2] * dir[2];
	if (z2 >= x2 && z2 >= y2)
	{
		*i = dir[2] > 0.0f ? 0 : 1;
		*j = dir[2] > 0.0f ? 1 : 0;
	}
	else if (y2 >= x2 && y2 >= z2)
	{
		*i = dir[1] > 0.0f ? 2 : 0;
		*j = dir[1] > 0.0f ? 0 : 2;
	}
	else
	{
		*i = dir[0] > 0.0f ? 1 : 2;
		*j = dir[0] > 0.0f ? 2 : 1;
	}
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

// 825D8AF8  universal/com_math.cpp:830  Store 14030B200
vec_t Vec2NormalizeTo(const vec2_t v, vec2_t out)
{
	float length = sqrtf(v[0] * v[0] + v[1] * v[1]);
	float ilength = 1.0f / (-length >= 0.0f ? 1.0f : length);
	out[0] = v[0] * ilength;
	out[1] = ilength * v[1];
	return length;
}

// 825D8BC0  universal/com_math.cpp:864  Store 140309CA0
void Vec3Rotate(const vec3_t in, const vec3_t matrix[3], vec3_t out)
{
	iassert_at(865, in != out);
	for (int row = 0; row < 3; ++row)
		out[row] = matrix[row][0] * in[0] + matrix[row][1] * in[1] + matrix[row][2] * in[2];
}

// 825D8C88  universal/com_math.cpp:873  Store 14030B3C0
void Vec3RotateTranspose(const vec3_t in, const vec3_t matrix[3], vec3_t out)
{
	iassert_at(874, in != out);
	for (int column = 0; column < 3; ++column)
		out[column] = matrix[0][column] * in[0] + matrix[1][column] * in[1] + matrix[2][column] * in[2];
}

// 825D8D50  universal/com_math.cpp:882  Store 14030AA90
void RotationMatrix(const vec3_t dir, float radians, vec3_t matrix[3])
{
	float c = (float)cos(radians);
	float s = (float)sin(radians);
	float t = 1.0f - c;
	float x = dir[0], y = dir[1], z = dir[2];
	float xy = y * t * x, yz = z * t * y, xz = x * t * z;
	matrix[0][0] = x * t * x + c;
	matrix[0][1] = xy - z * s;
	matrix[0][2] = xz + y * s;
	matrix[1][0] = xy + z * s;
	matrix[1][1] = y * t * y + c;
	matrix[1][2] = yz - x * s;
	matrix[2][0] = xz - y * s;
	matrix[2][1] = yz + x * s;
	matrix[2][2] = z * t * z + c;
}

// 825D8EA8  universal/com_math.cpp:916  Store 14030A8D0
void RotatePointAroundVector(vec3_t dst, const vec3_t dir, const vec3_t point, float degrees)
{
	vec3_t rotation[3];
	RotationMatrix(dir, degrees * DEG2RAD, rotation);
	Vec3Rotate(point, rotation, dst);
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

// 825D9388  universal/com_math.cpp:1111  Store 14030B630
void YawVectors(float yaw, vec3_t forward, vec3_t right)
{
	float radians = yaw * DEG2RAD;
	float s = (float)sin(radians);
	float c = (float)cos(radians);
	if (forward)
	{
		forward[0] = c;
		forward[1] = s;
		forward[2] = 0.0f;
	}
	if (right)
	{
		right[0] = s;
		right[1] = -c;
		right[2] = 0.0f;
	}
}

// 825D9428  universal/com_math.cpp:1137  Store 14030B5B0
void YawVectors2D(float yaw, vec2_t forward, vec2_t right)
{
	float radians = yaw * DEG2RAD;
	float s = (float)sin(radians);
	float c = (float)cos(radians);
	if (forward)
	{
		forward[0] = c;
		forward[1] = s;
	}
	if (right)
	{
		right[0] = s;
		right[1] = -c;
	}
}

// 825D94B8  universal/com_math.cpp:1166  Store 140309DF0
void PerpendicularVector(const vec3_t src, vec3_t dst)
{
	vec3_t squared = { src[0] * src[0], src[1] * src[1], src[2] * src[2] };
	int pos = squared[1] < squared[0] ? 1 : 0;
	if (squared[2] < squared[pos])
		pos = 2;
	float scale = -src[pos];
	dst[0] = src[0] * scale;
	dst[1] = scale * src[1];
	dst[2] = scale * src[2];
	dst[pos] += 1.0f;
	Vec3Normalize(dst);
}

// 825D9850  universal/com_math.cpp:1240  Store 14030A1B0
void ProjectPointOntoVectorDir(const vec3_t point, const vec3_t start, const vec3_t dir, vec3_t projected, float *distance)
{
	float d = (point[1] - start[1]) * dir[1] + (point[0] - start[0]) * dir[0] + (point[2] - start[2]) * dir[2];
	for (int i = 0; i < 3; ++i)
		projected[i] = d * dir[i] + start[i];
	*distance = d;
}

// 825D9CB8  universal/com_math.cpp:1357  Store 140309FD0
float PointToLineSegmentDistSq(const vec3_t point, const vec3_t start, const vec3_t end)
{
	vec3_t delta, segment;
	for (int i = 0; i < 3; ++i)
	{
		delta[i] = point[i] - start[i];
		segment[i] = end[i] - start[i];
	}
	float dot = delta[1] * segment[1] + delta[0] * segment[0] + delta[2] * segment[2];
	if (!(dot < 0.0f))
	{
		float lengthSq = segment[1] * segment[1] + segment[0] * segment[0] + segment[2] * segment[2];
		iassert_at(1375, lengthSq != 0.0f);
		if (dot > lengthSq)
		{
			for (int i = 0; i < 3; ++i)
				delta[i] = point[i] - end[i];
		}
		else
		{
			float scale = -(dot / lengthSq);
			for (int i = 0; i < 3; ++i)
				delta[i] += segment[i] * scale;
		}
	}
	return delta[1] * delta[1] + delta[0] * delta[0] + delta[2] * delta[2];
}

// 825D9FC0  universal/com_math.cpp:1413  Store 1403075E0
void ClosestApproachOfTwoLines(const vec3_t p1, const vec3_t dir1, const vec3_t p2, const vec3_t dir2, float *t1, float *t2)
{
	float a = dir1[0] * dir1[0] + dir1[1] * dir1[1] + dir1[2] * dir1[2];
	float b = -(dir2[0] * dir1[0] + dir2[1] * dir1[1] + dir2[2] * dir1[2]);
	float c = dir2[0] * dir2[0] + dir2[1] * dir2[1] + dir2[2] * dir2[2];
	vec3_t delta = { p1[0] - p2[0], p1[1] - p2[1], p1[2] - p2[2] };
	float d = dir1[1] * delta[1] + dir1[0] * delta[0] + dir1[2] * delta[2];
	float det = c * a - b * b;
	if (det * det > fabsf(b * a) * 0.0001f)
	{
		float e = -(dir2[1] * delta[1] + dir2[0] * delta[0] + dir2[2] * delta[2]);
		float invDet = 1.0f / det;
		*t1 = (e * b - d * c) * invDet;
		*t2 = (d * b - e * a) * invDet;
	}
	else
	{
		iassert_at(1442, a > 0.00001f);
		*t1 = -d / a;
		*t2 = 0.0f;
	}
}

// 825DA1A8  universal/com_math.cpp:1471  Store 1403085D0
void MatrixIdentity44(float out[4][4])
{
	for (int row = 0; row < 4; ++row)
		for (int column = 0; column < 4; ++column)
			out[row][column] = row == column ? 1.0f : 0.0f;
}

// 825DA2B8  universal/com_math.cpp:1507  Store 140309770
void MatrixMultiply(const vec3_t in1[3], const vec3_t in2[3], vec3_t out[3])
{
	for (int row = 0; row < 3; ++row)
		for (int column = 0; column < 3; ++column)
			out[row][column] = in1[row][0] * in2[0][column] + in1[row][1] * in2[1][column] + in1[row][2] * in2[2][column];
}

// 825DA820  universal/com_math.cpp:1590  Store 1403091B0
void MatrixMultiply43(const vec3_t in1[4], const vec3_t in2[4], vec3_t out[4])
{
	for (int column = 0; column < 3; ++column)
		for (int row = 0; row < 3; ++row)
			out[row][column] = in1[row][0] * in2[0][column] + in1[row][1] * in2[1][column] + in1[row][2] * in2[2][column];

	MatrixTransformVector43(in1[3], in2, out[3]);
}

// 825DABF8  universal/com_math.cpp:1668  Store 1403074E0
void MatrixTranspose(const vec3_t in[3], vec3_t out[3])
{
	iassert_at(1669, in != out);
	for (int row = 0; row < 3; ++row)
		for (int column = 0; column < 3; ++column)
			out[row][column] = in[column][row];
}

// 825DAD68  universal/com_math.cpp:1726  Store 140308EC0
void MatrixInverse(const vec3_t in[3], vec3_t out[3])
{
	float c0 = in[1][1] * in[2][2] - in[1][2] * in[2][1];
	float c1 = in[0][1] * in[2][2] - in[0][2] * in[2][1];
	float c2 = in[0][1] * in[1][2] - in[0][2] * in[1][1];
	float invDet = 1.0f / (c0 * in[0][0] - c1 * in[1][0] + c2 * in[2][0]);

	out[0][0] = c0 * invDet;
	out[0][1] = -c1 * invDet;
	out[0][2] = c2 * invDet;
	out[1][0] = -(in[1][0] * in[2][2] - in[2][0] * in[1][2]) * invDet;
	out[1][1] = (in[0][0] * in[2][2] - in[2][0] * in[0][2]) * invDet;
	out[1][2] = -(in[0][0] * in[1][2] - in[1][0] * in[0][2]) * invDet;
	out[2][0] = (in[2][1] * in[1][0] - in[2][0] * in[1][1]) * invDet;
	out[2][1] = -(in[2][1] * in[0][0] - in[2][0] * in[0][1]) * invDet;
	out[2][2] = (in[1][1] * in[0][0] - in[1][0] * in[0][1]) * invDet;
}

// 825DAF70  universal/com_math.cpp:1757  Store 140309070
void MatrixInverseOrthogonal43(const vec3_t in[4], vec3_t out[4])
{
	MatrixTranspose(in, out);
	// Subtraction from +0 matches the original on a +0 translation.
	vec3_t offset = { 0.0f - in[3][0], 0.0f - in[3][1], 0.0f - in[3][2] };
	Vec3RotateTranspose(offset, out, out[3]);
}

// 825DB2D0  universal/com_math.cpp:1927  Store 140309A20
void MatrixTransformVector43(const vec3_t in, const vec3_t matrix[4], vec3_t out)
{
	for (int i = 0; i < 3; ++i)
		out[i] = matrix[0][i] * in[0] + matrix[1][i] * in[1] + matrix[2][i] * in[2] + matrix[3][i];
}

// 825DB3B0  universal/com_math.cpp:1941  Store 140309C00
void MatrixTransposeTransformVector43(const vec3_t in, const vec3_t matrix[4], vec3_t out)
{
	vec3_t offset = { in[0] - matrix[3][0], in[1] - matrix[3][1], in[2] - matrix[3][2] };
	Vec3Rotate(offset, matrix, out);
}

// 825DB4F8  universal/com_math.cpp:1976  Store 14030B480
void VectorAngleMultiply(vec3_t v, float angle)
{
	float radians = angle * DEG2RAD;
	float s = (float)sin(radians);
	float c = (float)cos(radians);
	float y = v[1];
	v[1] = y * c + v[0] * s;
	v[0] = v[0] * c - y * s;
}

// 825DB578  universal/com_math.cpp:1995  Store 14030A340
void QuatInverse(const vec4_t quat, vec4_t out)
{
	out[0] = -quat[0];
	out[1] = -quat[1];
	out[2] = -quat[2];
	out[3] = quat[3];
}

// 825DB5A8  universal/com_math.cpp:2009  Store 14030A730
void QuatToAxis(const vec4_t quat, vec3_t axis[3])
{
	float x = quat[0], y = quat[1], z = quat[2], w = quat[3];
	float scale = 2.0f / (y * y + x * x + z * z + w * w);
	// The original multiplies squares by scale, but uses scaled components for the mixed terms.
	float xx = x * x * scale, yy = y * y * scale, zz = z * z * scale;
	float xy = y * (x * scale), xz = z * (x * scale), yz = z * (y * scale);
	float wx = w * (x * scale), wy = w * (y * scale), wz = w * (z * scale);
	axis[0][0] = 1.0f - (zz + yy);
	axis[0][1] = wz + xy;
	axis[0][2] = xz - wy;
	axis[1][0] = xy - wz;
	axis[1][1] = 1.0f - (zz + xx);
	axis[1][2] = yz + wx;
	axis[2][0] = wy + xz;
	axis[2][1] = yz - wx;
	axis[2][2] = 1.0f - (yy + xx);
}

// 825DB6F0  universal/com_math.cpp:2054  Store 14030AF60
void UnitQuatToAxis(const vec4_t quat, vec3_t axis[3])
{
	float x = quat[0], y = quat[1], z = quat[2], w = quat[3];
	float x2 = x + x, y2 = y + y, z2 = z + z;
	axis[0][0] = 1.0f - (z * z2 + y * y2);
	axis[0][1] = w * z2 + y * x2;
	axis[0][2] = z * x2 - w * y2;
	axis[1][0] = y * x2 - w * z2;
	axis[1][1] = 1.0f - (z * z2 + x * x2);
	axis[1][2] = z * y2 + w * x2;
	axis[2][0] = w * y2 + z * x2;
	axis[2][1] = z * y2 - w * x2;
	axis[2][2] = 1.0f - (y * y2 + x * x2);
}

// 825DB870  universal/com_math.cpp:2090  Store 14030B090
void UnitQuatToForward(const vec4_t quat, vec3_t forward)
{
	float x = quat[0], y = quat[1], z = quat[2], w = quat[3];
	float a = y * y + z * z;
	float b = w * z + x * y;
	float c = x * z - w * y;
	forward[0] = 1.0f - (a + a);
	forward[1] = b + b;
	forward[2] = c + c;
}

// 825DB9B0  universal/com_math.cpp:2100  Store 14030A4D0
void QuatNlerp(const vec4_t from, const vec4_t to, float fraction, vec4_t out)
{
	float dot = to[0] * from[0] + to[1] * from[1] + from[2] * to[2] + from[3] * to[3];
	float a = 1.0f - fraction;
	float b = dot >= 0.0f ? fraction : -fraction;
	for (int i = 0; i < 4; ++i)
		out[i] = to[i] * b + from[i] * a;
	Vec4Normalize(out);
}

// 825DBA50  universal/com_math.cpp:2114  Store 14030A5B0
void QuatSlerp(const vec4_t from, const vec4_t to, float fraction, vec4_t out)
{
	float dot = to[0] * from[0] + to[1] * from[1] + from[2] * to[2] + from[3] * to[3];
	float sign = dot >= 0.0f ? 1.0f : -1.0f;
	float cosAngle = sign * dot;
	float a, b;
	if (cosAngle > 0.95f)
	{
		a = 1.0f - fraction;
		b = fraction;
	}
	else
	{
		float angle = acosf(cosAngle);
		float delta = angle * fraction;
		a = sinf(angle - delta);
		b = sinf(delta);
	}
	b *= sign;
	for (int i = 0; i < 4; ++i)
		out[i] = to[i] * b + from[i] * a;
	Vec4Normalize(out);
}

// 825DBCA8  universal/com_math.cpp:2221  Store 14030AC10
float RotationToYaw(const vec2_t rotation)
{
	float x = rotation[0], y = rotation[1];
	float lengthSq = y * y + x * x;
	iassert_at(2228, lengthSq != 0.0f);
	float scale = 2.0f / lengthSq;
	return (float)(atan2(y * x * scale, 1.0f - scale * (x * x)) * RAD2DEG);
}

// 825DBF78  universal/com_math.cpp:2310  Store 140306B80
void AngleAxisToQuat(float degrees, const vec3_t axis, vec4_t quat)
{
	float halfAngle = degrees * (M_PI / 360.0f);
	quat[3] = (float)cos(halfAngle);
	float s = (float)sin(halfAngle);
	for (int i = 0; i < 3; ++i)
		quat[i] = s * axis[i];
}

// 825DC138  universal/com_math.cpp:2373  Store 140309900
void MatrixRotationZ(vec3_t out[3], float angle)
{
	float radians = angle * DEG2RAD;
	float s = (float)sin(radians);
	float c = (float)cos(radians);
	out[0][0] = c;
	out[0][1] = -s;
	out[0][2] = 0.0f;
	out[1][0] = s;
	out[1][1] = c;
	out[1][2] = 0.0f;
	out[2][0] = 0.0f;
	out[2][1] = 0.0f;
	out[2][2] = 1.0f;
}

// 825DC1D0  universal/com_math.cpp:2392  Store 1403081A0
void FinitePerspectiveMatrix(float tanHalfFovX, float tanHalfFovY, float zNear, float zFar, float out[4][4])
{
	iassert_at(2393, out);
	// Store (D3D9) maps near to 0 and far to 1. The Xenon projection reverses them.
	for (int row = 0; row < 4; ++row)
		for (int column = 0; column < 4; ++column)
			out[row][column] = 0.0f;
	out[0][0] = 1.0f / tanHalfFovX;
	out[1][1] = 1.0f / tanHalfFovY;
	out[2][2] = -zFar / (zNear - zFar);
	out[2][3] = 1.0f;
	out[3][2] = (zNear * zFar) / (zNear - zFar);
}

// 825DC318  universal/com_math.cpp:2422  Store 140308290
void InfinitePerspectiveMatrix(float tanHalfFovX, float tanHalfFovY, float zNear, float out[4][4])
{
	iassert_at(2427, out);
	iassert_at(2428, zNear > 0.0f);
	const float scale = 2047.0f / 2048.0f;
	for (int row = 0; row < 4; ++row)
		for (int column = 0; column < 4; ++column)
			out[row][column] = 0.0f;
	out[0][0] = scale / tanHalfFovX;
	out[1][1] = scale / tanHalfFovY;
	out[2][2] = scale;
	out[2][3] = 1.0f;
	out[3][2] = -zNear * scale;
}

// 825DC518  universal/com_math.cpp:2477  Store 140308460
void MatrixForViewer(const vec3_t origin, const vec3_t axis[3], float out[4][4])
{
	iassert_at(2478, out);
	iassert_at(2479, origin);
	iassert_at(2480, axis);
	MatrixForViewerNoOrigin(axis, out);
	for (int column = 0; column < 3; ++column)
		out[3][column] = -(out[1][column] * origin[1] + out[0][column] * origin[0] + out[2][column] * origin[2]);
}

// 825DC698  universal/com_math.cpp:2505  Store 140308550
void MatrixForViewerNoOrigin(const vec3_t axis[3], float out[4][4])
{
	iassert_at(2506, out);
	iassert_at(2507, axis);
	for (int row = 0; row < 3; ++row)
	{
		out[row][0] = -axis[1][row];
		out[row][1] = axis[2][row];
		out[row][2] = axis[0][row];
		out[row][3] = 0.0f;
		out[3][row] = 0.0f;
	}
	out[3][3] = 1.0f;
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

// 825DCA60  universal/com_math.cpp:2619  Store 140307520
int BoundsOverlap2D(const vec2_t mins0, const vec2_t maxs0, const vec2_t mins1, const vec2_t maxs1)
{
	// Each original comparison rejects on JA. A NaN is not a separating boundary.
	if (mins0[0] > maxs1[0] || mins1[0] > maxs0[0] || mins0[1] > maxs1[1] || mins1[1] > maxs0[1])
		return 0;
	return 1;
}

// 825DCB10  universal/com_math.cpp:2639  Store 140308150
void ExpandBounds2D(const vec2_t mins, const vec2_t maxs, vec2_t expandedMins, vec2_t expandedMaxs)
{
	for (int i = 0; i < 2; ++i)
	{
		if (mins[i] < expandedMins[i])
			expandedMins[i] = mins[i];
		if (maxs[i] > expandedMaxs[i])
			expandedMaxs[i] = maxs[i];
	}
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

// 825DCC98  universal/com_math.cpp:2703  Store 140306E10
void AxisRandomAroundForward(const vec3_t forward, vec3_t left, vec3_t up)
{
	iassert_at(2707, forward);
	iassert_at(2708, left);
	iassert_at(2709, up);
	vec3_t seed = { -forward[2], forward[0], -forward[1] };
	vec3_t projected;
	ProjectPointOnPlane(seed, forward, projected);
	RotatePointAroundVector(left, forward, projected, random() * 360.0f);
	Vec3Normalize(left);
	up[0] = forward[1] * left[2] - forward[2] * left[1];
	up[1] = left[0] * forward[2] - left[2] * forward[0];
	up[2] = forward[0] * left[1] - forward[1] * left[0];
}

// 825DCEF8  universal/com_math.cpp:2746  Store 14030B500
void YawToAxis(float yaw, vec3_t axis[3])
{
	vec3_t right;
	YawVectors(yaw, axis[0], right);
	for (int i = 0; i < 3; ++i)
		axis[1][i] = 0.0f - right[i];
	axis[2][0] = 0.0f;
	axis[2][1] = 0.0f;
	axis[2][2] = 1.0f;
}

// 825DCF80  universal/com_math.cpp:2766  Store 1403070E0
void AxisToAngles(const vec3_t axis[3], vec3_t angles)
{
	vectoangles(axis[0], angles);

	float yaw = -angles[YAW] * DEG2RAD;
	float sy = (float)sin(yaw), cy = (float)cos(yaw);
	float x = cy * axis[1][0] - sy * axis[1][1];
	float y = cy * axis[1][1] + sy * axis[1][0];
	float pitch = -angles[PITCH] * DEG2RAD;
	float sp = (float)sin(pitch), cp = (float)cos(pitch);
	vec3_t left = { axis[1][2] * sp + x * cp, y, axis[1][2] * cp - x * sp };

	float roll = vectosignedpitch(left);
	if (y < 0.0f)
		angles[ROLL] = roll < 0.0f ? roll + 180.0f : roll - 180.0f;
	else
		angles[ROLL] = -roll;
}

// 825DDAB8  universal/com_math.cpp:2974  Store 14030A230
int ProjectedWindingContainsCoplanarPoint(const vec3_t *verts, int count, int i, int j, const vec3_t point)
{
	int prev = count > 0 ? count - 1 : 0;
	for (int k = 0; k < count; ++k)
	{
		float side = (verts[k][j] - verts[prev][j]) * (point[i] - verts[prev][i])
			+ (verts[prev][i] - verts[k][i]) * (point[j] - verts[prev][j]);
		if (side < 0.0f)
			return 0;
		prev = k;
	}
	return 1;
}

// 825DE198  universal/com_math.cpp:3112  Store 14030A150
void ProjectPointOnPlane(const vec3_t point, const vec3_t normal, vec3_t projected)
{
	float d = -(normal[0] * point[0] + normal[1] * point[1] + normal[2] * point[2]);
	for (int i = 0; i < 3; ++i)
		projected[i] = normal[i] * d + point[i];
}

// 825DE4E8  universal/com_math.cpp:3284  Store 1403077D0
float ColorNormalize(const vec3_t in, vec3_t out)
{
	float max = in[1] > in[0] ? in[1] : in[0];
	max = in[2] > max ? in[2] : max;
	if (max == 0.0f)
	{
		out[0] = out[1] = out[2] = 1.0f;
		return 0.0f;
	}
	float scale = 1.0f / max;
	out[0] = in[0] * scale;
	out[1] = scale * in[1];
	out[2] = scale * in[2];
	return max;
}

// 825DE888  universal/com_math.cpp:3411  Store 140309E90
float PitchForYawOnNormal(float yaw, const vec3_t normal)
{
	float radians = yaw * DEG2RAD;
	float c = (float)cos(radians);
	float s = (float)sin(radians);
	if (normal[2] == 0.0f)
		return 270.0f;
	return atanf((s * normal[1] + c * normal[0]) / normal[2]) * 180.0f / M_PI;
}

// 825DE980  universal/com_math.cpp:3441  Store 140309D20
void NearestPitchAndYawOnPlane(const vec3_t angles, const vec3_t normal, vec3_t out)
{
	vec3_t forward;
	AngleVectors(angles, forward, 0, 0);
	ProjectPointOnPlane(forward, normal, forward);
	vectoangles(forward, out);
}

// 825DEA20  universal/com_math.cpp:3465  Store 140308210
unsigned int *GetRandSeed()
{
	return &holdrand;
}

// 825DEA30  universal/com_math.cpp:3473  Store 14030B6F0
float flrand(float min, float max)
{
	holdrand = holdrand * 214013u + 2531011u;
	return (float)(holdrand >> 17) * (max - min) * (1.0f / 32768.0f) + min;
}

// 825DEA80  universal/com_math.cpp:3487  Store 14030B730
int irand(int min, int max)
{
	holdrand = holdrand * 214013u + 2531011u;
	// Store subtracts in 32 bits, sign-extends the difference, then shifts the product arithmetically.
	int span = (int)((unsigned int)max - (unsigned int)min);
	long long offset = ((long long)(holdrand >> 17) * span) >> 15;
	return (int)((unsigned int)min + (unsigned int)offset);
}

// 825DECA0  universal/com_math.cpp:3506  Store 140307270
void AxisToQuat(const vec3_t axis[3], vec4_t quat)
{
	// Preserve the candidate order: at a half turn the trace-based quaternion may vanish.
	float xx = axis[0][0], yy = axis[1][1], zz = axis[2][2];
	float dx = axis[1][2] - axis[2][1];
	float dy = axis[2][0] - axis[0][2];
	float dz = axis[0][1] - axis[1][0];

	float x = dx, y = dy, z = dz, w = xx + yy + zz + 1.0f;
	float sizeSq = x * x + y * y + z * z + w * w;
	if (!(sizeSq >= 1.0f))
	{
		float xz = axis[0][2] + axis[2][0];
		float yz = axis[2][1] + axis[1][2];
		x = xz;
		y = yz;
		z = zz - yy - xx + 1.0f;
		w = dz;
		sizeSq = x * x + y * y + z * z + w * w;
		if (!(sizeSq >= 1.0f))
		{
			float xy = axis[1][0] + axis[0][1];
			x = xx - yy - zz + 1.0f;
			y = xy;
			z = xz;
			w = dx;
			sizeSq = x * x + y * y + z * z + w * w;
			if (!(sizeSq >= 1.0f))
			{
				x = xy;
				y = yy - xx - zz + 1.0f;
				z = yz;
				w = dy;
				sizeSq = y * y + x * x + z * z + w * w;
			}
		}
	}
	iassert_at(3559, sizeSq != 0.0f);
	float invLength = 1.0f / sqrtf(sizeSq);
	quat[0] = x * invLength;
	quat[1] = y * invLength;
	quat[2] = z * invLength;
	quat[3] = w * invLength;
}

// 825DEEA8  universal/com_math.cpp:3567  Store 14030A380
void QuatLerp(const vec4_t from, const vec4_t to, float fraction, vec4_t out)
{
	float dot = to[1] * from[1] + to[0] * from[0] + from[2] * to[2] + from[3] * to[3];
	if (!(dot >= 0.0f))
	{
		for (int i = 0; i < 4; ++i)
			out[i] = -to[i];
		to = out;
	}
	for (int i = 0; i < 4; ++i)
		out[i] = (to[i] - from[i]) * fraction + from[i];
}

// 825DF308  universal/com_math.cpp:3670  Store 140307840
bool CullBoxFromCone(const vec3_t origin, const vec3_t dir, float cosHalfFov, const Bounds *bounds)
{
	vec3_t delta, corner;
	for (int i = 0; i < 3; ++i)
	{
		delta[i] = bounds->midPoint[i] - origin[i];
		corner[i] = bounds->halfSize[i] * (dir[i] >= 0.0f ? 1.0f : -1.0f);
	}
	float dist = delta[1] * dir[1] + delta[0] * dir[0] + delta[2] * dir[2];
	if (dist >= corner[1] * dir[1] + corner[0] * dir[0] + corner[2] * dir[2])
		return true;

	vec3_t lateral;
	for (int i = 0; i < 3; ++i)
		lateral[i] = dir[i] * -dist + delta[i];
	float lateralSq = lateral[1] * lateral[1] + lateral[0] * lateral[0] + lateral[2] * lateral[2];
	float cosSq = cosHalfFov * cosHalfFov;
	float sinSq = 1.0f - cosSq;
	if (dist * dist * sinSq >= cosSq * lateralSq)
		return false;

	float scale = cosHalfFov / sqrtf(sinSq * lateralSq);
	vec3_t normal;
	for (int i = 0; i < 3; ++i)
		normal[i] = lateral[i] * scale + dir[i];
	float separation = normal[1] * delta[1] + normal[0] * delta[0] + normal[2] * delta[2];
	for (int i = 0; i < 3; ++i)
		separation -= fabsf(normal[i] * bounds->halfSize[i]);
	return separation >= 0.0f;
}

// 825DF4A0  universal/com_math.cpp:3729  Store 140307DA0
bool CullBoxFromSphere(const vec3_t origin, float radius, const Bounds *bounds)
{
	vec3_t delta;
	for (int i = 0; i < 3; ++i)
	{
		float d = fabsf(origin[i] - bounds->midPoint[i]) - bounds->halfSize[i];
		delta[i] = d > 0.0f ? d : 0.0f;
	}
	return delta[1] * delta[1] + delta[0] * delta[0] + delta[2] * delta[2] > radius * radius;
}

// 825DF520  universal/com_math.cpp:3744  Store 140309F30
bool PointInsideCone(const vec3_t origin, const vec3_t dir, float cosHalfFov, float length, const vec3_t point)
{
	vec3_t delta = { point[0] - origin[0], point[1] - origin[1], point[2] - origin[2] };
	float dist = delta[1] * dir[1] + delta[0] * dir[0] + delta[2] * dir[2];
	if (dist > length)
		return false;
	// The Store test squares both terms. There is no rejection solely for a negative projection.
	float distSq = delta[1] * delta[1] + delta[0] * delta[0] + delta[2] * delta[2];
	return dist * dist > distSq * (cosHalfFov * cosHalfFov);
}

// 825DF690  universal/com_math.cpp:3764  Store 140307AC0
bool CullBoxFromConicSectionOfSphere(const vec3_t origin, const vec3_t dir, float cosHalfFov, float radius, const Bounds *bounds)
{
	return CullBoxFromSphere(origin, radius, bounds) || CullBoxFromCone(origin, dir, cosHalfFov, bounds);
}

// 825DF868  universal/com_math.cpp:3833  Store 140307E20
bool CullSphereFromCone(const vec3_t origin, const vec3_t dir, float cosHalfFov, const vec3_t center, float radius)
{
	iassert_at(3842, cosHalfFov >= 0.0f);
	vec3_t delta = { center[0] - origin[0], center[1] - origin[1], center[2] - origin[2] };
	float dist = dir[1] * delta[1] + dir[0] * delta[0] + dir[2] * delta[2];
	if (dist >= radius)
		return true;
	for (int i = 0; i < 3; ++i)
		delta[i] += dir[i] * -dist;
	float cosSq = cosHalfFov * cosHalfFov;
	float tangent = sqrtf(1.0f - cosSq) * dist - radius;
	float lateralSq = delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2];
	return lateralSq * cosSq >= tangent * tangent;
}

// 825DFD88  universal/com_math.cpp:4020  Store 14030AC70
void TanHalfAngles(float fov, float aspect, float *tanHalfFovX, float *tanHalfFovY)
{
	float scale = (float)tan(fov * DEG2RAD * 0.5f) * 0.75f;
	*tanHalfFovX = scale * aspect;
	*tanHalfFovY = scale;
}

// 825DFE38  universal/com_math.cpp:934  Store 14030B2A0
void Vec3Basis_RightHanded(const vec3_t forward, vec3_t left, vec3_t up)
{
	PerpendicularVector(forward, up);
	left[0] = up[1] * forward[2] - forward[1] * up[2];
	left[1] = forward[0] * up[2] - up[0] * forward[2];
	left[2] = forward[1] * up[0] - forward[0] * up[1];
}

// 825DFE70  universal/com_math.cpp:1069  Store 14030ACD0
void UnitQuatToAngles(const vec4_t quat, vec3_t angles)
{
	vec3_t axis[3];
	UnitQuatToAxis(quat, axis);
	AxisToAngles(axis, angles);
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
