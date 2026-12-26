// universal/com_math.h, as far as the reconstruction needs it (prototypes from the iw5mp_xenon PDB and MAP).
#pragma once

typedef float vec_t;
typedef vec_t vec2_t[2];
typedef vec_t vec3_t[3];
typedef vec_t vec4_t[4];

// iw5mp_xenon PDB: Bounds (size 0x18), identical on x64.
struct Bounds
{
	vec3_t midPoint;
	vec3_t halfSize;
};

#define PITCH 0
#define YAW 1
#define ROLL 2

signed char ClampChar(const int i);
vec_t Vec2Normalize(vec2_t v);
float vectoyaw(const vec2_t vec);
float vectosignedyaw(const vec2_t vec);
float vectopitch(const vec3_t vec);
float vectosignedpitch(const vec3_t vec);
void vectoangles(const vec3_t vec, vec3_t angles);
void vectosignedangles(const vec3_t vec, vec3_t angles);
void AnglesSubtract(const vec3_t v1, const vec3_t v2, vec3_t v3);
float AngleNormalize360(float angle);
float AngleDelta(float angle1, float angle2);
void AddPointToBounds2D(const vec2_t v, vec2_t mins, vec2_t maxs);
void AxisClear(vec3_t axis[3]);
void AxisCopy(const vec3_t in[3], vec3_t out[3]);
void MatrixMultiply44(const float in1[4][4], const float in2[4][4], float out[4][4]);
void MatrixTransformVector44(const float vec[4], const float mat[4][4], float out[4]);
void MatrixTranspose44(const float in[4][4], float out[4][4]);
void MatrixInverse44(const float in[4][4], float out[4][4]);
void MatrixSet44(float out[4][4], const vec3_t origin, const vec3_t axis[3], float scale);

vec_t Vec3Normalize(vec3_t v);
#if defined(_WIN32)  // The POSIX host replay has a different random() in <stdlib.h>.
float random();
#endif
float crandom();
int RandWithSeed(int *seed);
float LinearTrack(float target, float current, float rate, float deltaTime);
float LinearTrackAngle(float target, float current, float rate, float deltaTime);
float DiffTrack(float target, float current, float rate, float deltaTime);
float DiffTrackAngle(float target, float current, float rate, float deltaTime);
float GraphGetValueFromFraction(int knotCount, const vec2_t *knots, float fraction);
float Q_acos(float value);
unsigned char DirToByte(const vec3_t dir);
void ByteToDir(int b, vec3_t dir);
int VecNCompareCustomEpsilon(const float *a, const float *b, float epsilon, int count);
float Vec2Distance(const vec2_t v1, const vec2_t v2);
float Vec2DistanceSq(const vec2_t v1, const vec2_t v2);
void Vec3ProjectionCoords(const vec3_t dir, int *i, int *j);
vec_t Vec2NormalizeTo(const vec2_t v, vec2_t out);
void Vec3Rotate(const vec3_t in, const vec3_t matrix[3], vec3_t out);
void Vec3RotateTranspose(const vec3_t in, const vec3_t matrix[3], vec3_t out);
void RotationMatrix(const vec3_t dir, float radians, vec3_t matrix[3]);
void RotatePointAroundVector(vec3_t dst, const vec3_t dir, const vec3_t point, float degrees);
void YawVectors(float yaw, vec3_t forward, vec3_t right);
void YawVectors2D(float yaw, vec2_t forward, vec2_t right);
void PerpendicularVector(const vec3_t src, vec3_t dst);
void ProjectPointOntoVectorDir(const vec3_t point, const vec3_t start, const vec3_t dir, vec3_t projected, float *distance);
float PointToLineSegmentDistSq(const vec3_t point, const vec3_t start, const vec3_t end);
void ClosestApproachOfTwoLines(const vec3_t p1, const vec3_t dir1, const vec3_t p2, const vec3_t dir2, float *t1, float *t2);
void MatrixIdentity44(float out[4][4]);
void MatrixMultiply(const vec3_t in1[3], const vec3_t in2[3], vec3_t out[3]);
void MatrixMultiply43(const vec3_t in1[4], const vec3_t in2[4], vec3_t out[4]);
void MatrixTranspose(const vec3_t in[3], vec3_t out[3]);
void MatrixInverse(const vec3_t in[3], vec3_t out[3]);
void MatrixInverseOrthogonal43(const vec3_t in[4], vec3_t out[4]);
void MatrixTransformVector43(const vec3_t in, const vec3_t matrix[4], vec3_t out);
void MatrixTransposeTransformVector43(const vec3_t in, const vec3_t matrix[4], vec3_t out);
void VectorAngleMultiply(vec3_t v, float angle);
void QuatInverse(const vec4_t quat, vec4_t out);
void QuatToAxis(const vec4_t quat, vec3_t axis[3]);
void UnitQuatToAxis(const vec4_t quat, vec3_t axis[3]);
void UnitQuatToForward(const vec4_t quat, vec3_t forward);
void QuatNlerp(const vec4_t from, const vec4_t to, float fraction, vec4_t out);
void QuatSlerp(const vec4_t from, const vec4_t to, float fraction, vec4_t out);
float RotationToYaw(const vec2_t rotation);
void AngleAxisToQuat(float degrees, const vec3_t axis, vec4_t quat);
void MatrixRotationZ(vec3_t out[3], float angle);
void FinitePerspectiveMatrix(float tanHalfFovX, float tanHalfFovY, float zNear, float zFar, float out[4][4]);
void InfinitePerspectiveMatrix(float tanHalfFovX, float tanHalfFovY, float zNear, float out[4][4]);
void MatrixForViewer(const vec3_t origin, const vec3_t axis[3], float out[4][4]);
void MatrixForViewerNoOrigin(const vec3_t axis[3], float out[4][4]);
int BoundsOverlap2D(const vec2_t mins0, const vec2_t maxs0, const vec2_t mins1, const vec2_t maxs1);
void ExpandBounds2D(const vec2_t mins, const vec2_t maxs, vec2_t expandedMins, vec2_t expandedMaxs);
void AxisRandomAroundForward(const vec3_t forward, vec3_t left, vec3_t up);
void YawToAxis(float yaw, vec3_t axis[3]);
void AxisToAngles(const vec3_t axis[3], vec3_t angles);
int ProjectedWindingContainsCoplanarPoint(const vec3_t *verts, int count, int i, int j, const vec3_t point);
void ProjectPointOnPlane(const vec3_t point, const vec3_t normal, vec3_t projected);
float ColorNormalize(const vec3_t in, vec3_t out);
float PitchForYawOnNormal(float yaw, const vec3_t normal);
void NearestPitchAndYawOnPlane(const vec3_t angles, const vec3_t normal, vec3_t out);
unsigned int *GetRandSeed();
float flrand(float min, float max);
int irand(int min, int max);
void AxisToQuat(const vec3_t axis[3], vec4_t quat);
void QuatLerp(const vec4_t from, const vec4_t to, float fraction, vec4_t out);
bool CullBoxFromCone(const vec3_t origin, const vec3_t dir, float cosHalfFov, const Bounds *bounds);
bool CullBoxFromSphere(const vec3_t origin, float radius, const Bounds *bounds);
bool PointInsideCone(const vec3_t origin, const vec3_t dir, float cosHalfFov, float length, const vec3_t point);
bool CullBoxFromConicSectionOfSphere(const vec3_t origin, const vec3_t dir, float cosHalfFov, float radius, const Bounds *bounds);
bool CullSphereFromCone(const vec3_t origin, const vec3_t dir, float cosHalfFov, const vec3_t center, float radius);
void TanHalfAngles(float fov, float aspect, float *tanHalfFovX, float *tanHalfFovY);
void Vec3Basis_RightHanded(const vec3_t forward, vec3_t left, vec3_t up);
void UnitQuatToAngles(const vec4_t quat, vec3_t angles);
void AngleVectors(const vec3_t angles, vec3_t forward, vec3_t right, vec3_t up);
void AnglesToAxis(const vec3_t angles, vec3_t axis[3]);
void RadianToAxis(const vec3_t angles, vec3_t axis[3]);
vec_t Vec4Normalize(vec4_t v);
void AnglesToQuat(const vec3_t angles, vec4_t quat);
