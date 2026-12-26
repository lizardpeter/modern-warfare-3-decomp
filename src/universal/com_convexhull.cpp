// 2D hull construction. The order of the swaps and the order of the recursive calls affect which
// point wins when several are at the same distance from a hull edge.
#define IW5_ASSERT_FILE "c:\\trees\\iw5build4-iw\\iw5\\code_source\\src\\universal\\com_convexhull.cpp"
#include <iw5_assert.h>
#include <string.h>

#include "universal/com_convexhull.h"

// 825D4A58  universal/com_convexhull.cpp:8  (inlined in the Store build)
static inline void Com_SwapHullPoints(unsigned *pointOrder, unsigned i, unsigned j)
{
	unsigned t = pointOrder[i];
	pointOrder[i] = pointOrder[j];
	pointOrder[j] = t;
}

// 825D4A78  universal/com_convexhull.cpp:19  Store 140301C70
void Com_InitialHull(const vec2_t *points, unsigned *pointOrder, unsigned pointCount, unsigned *hull)
{
	// Keep the first minimum Y and the last maximum Y.
	unsigned low = 0, high = 0;
	pointOrder[0] = 0;
	for (unsigned i = 1; i < pointCount; ++i)
	{
		pointOrder[i] = i;
		if (points[i][1] >= points[high][1])
			high = i;
		else if (points[i][1] < points[low][1])
			low = i;
	}
	hull[0] = low;
	hull[1] = high;
	if (low > high)
	{
		Com_SwapHullPoints(pointOrder, low, pointCount - 1);
		Com_SwapHullPoints(pointOrder, high, pointCount - 2);
	}
	else
	{
		Com_SwapHullPoints(pointOrder, high, pointCount - 1);
		Com_SwapHullPoints(pointOrder, low, pointCount - 2);
	}
}

// 825D4D20  universal/com_convexhull.cpp:58  (inlined in the Store build)
static inline unsigned Com_AddPointToHull(unsigned point, unsigned newIndex, unsigned *hull, unsigned hullPointCount)
{
	memmove(hull + newIndex + 1, hull + newIndex, (hullPointCount - newIndex) * sizeof(unsigned));
	hull[newIndex] = point;
	return hullPointCount + 1;
}

static inline float HullDistance(const vec2_t point, const vec2_t normal, float offset)
{
	return (normal[1] * point[1] + normal[0] * point[0]) - offset;
}

// 825D4D98  universal/com_convexhull.cpp:69  Store 140301E60
unsigned Com_RecursivelyGrowHull(const vec2_t *points, unsigned *pointOrder, unsigned pointCount,
                               unsigned first, unsigned second, unsigned *hull, unsigned hullPointCount)
{
	const float *a = points[hull[first]];
	const float *b = points[hull[second]];
	vec2_t normal = { a[1] - b[1], b[0] - a[0] };
	Vec2Normalize(normal);
	float offset = normal[1] * a[1] + normal[0] * a[0];

	// Partition the candidate list in place, keeping points strictly outside this edge at the front.
	int front = 0, back = (int)pointCount - 1;
	int farthest = -1;
	float maxDistance = 0.001f;
	while (front <= back)
	{
		float distance = HullDistance(points[pointOrder[front]], normal, offset);
		if (distance <= 0.0f)
		{
			while (back >= front)
			{
				distance = HullDistance(points[pointOrder[back]], normal, offset);
				if (distance > 0.0f)
					break;
				--back;
			}
			if (back < front)
				break;
			Com_SwapHullPoints(pointOrder, front, back--);
		}
		if (distance > maxDistance)
		{
			maxDistance = distance;
			farthest = front;
		}
		++front;
	}

	if (farthest < 0)
		return hullPointCount;
	Com_SwapHullPoints(pointOrder, farthest, back);
	hullPointCount = Com_AddPointToHull(pointOrder[back], first + 1, hull, hullPointCount);
	if (!back)
		return hullPointCount;

	// Grow the later edge first so inserting points cannot invalidate the earlier indices.
	hullPointCount = Com_RecursivelyGrowHull(points, pointOrder, back, first + 1, second ? first + 2 : 0, hull, hullPointCount);
	return Com_RecursivelyGrowHull(points, pointOrder, back, first, first + 1, hull, hullPointCount);
}

// 825D5188  universal/com_convexhull.cpp:157  Store 140301900
unsigned Com_GrowInitialHull(const vec2_t *points, unsigned *pointOrder, unsigned pointCount, unsigned *hull)
{
	const float *a = points[hull[0]];
	const float *b = points[hull[1]];
	vec2_t normal = { b[1] - a[1], a[0] - b[0] };
	Vec2Normalize(normal);
	float offset = normal[1] * a[1] + normal[0] * a[0];

	int front = 0, back = (int)pointCount - 1;
	int positive = -1, negative = -1;
	float maxDistance = 0.001f, minDistance = -0.001f;
	while (front <= back)
	{
		float distance = HullDistance(points[pointOrder[front]], normal, offset);
		if (distance < 0.0f)
		{
			if (distance < minDistance)
			{
				minDistance = distance;
				negative = front;
			}
			while (back >= front)
			{
				distance = HullDistance(points[pointOrder[back]], normal, offset);
				if (distance > 0.0f)
					break;
				if (distance < minDistance)
				{
					minDistance = distance;
					negative = back;
				}
				--back;
			}
			if (back < front)
				break;
			if (negative == front)
				negative = back;
			Com_SwapHullPoints(pointOrder, front, back--);
		}
		if (distance > maxDistance)
		{
			maxDistance = distance;
			positive = front;
		}
		++front;
	}

	if (positive < 0 && negative < 0)
		return 0;

	unsigned hullPointCount = 2;
	if (positive >= 0)
	{
		Com_SwapHullPoints(pointOrder, positive, back);
		hull[2] = pointOrder[back];
		hullPointCount = 3;
		if (back > 0)
		{
			hullPointCount = Com_RecursivelyGrowHull(points, pointOrder, back, 2, 0, hull, hullPointCount);
			hullPointCount = Com_RecursivelyGrowHull(points, pointOrder, back, 1, 2, hull, hullPointCount);
		}
	}
	if (negative >= 0)
	{
		Com_SwapHullPoints(pointOrder, negative, front);
		hullPointCount = Com_AddPointToHull(pointOrder[front], 1, hull, hullPointCount);
		unsigned remaining = pointCount - front - 1;
		if (remaining)
		{
			unsigned *otherSide = pointOrder + front + 1;
			hullPointCount = Com_RecursivelyGrowHull(points, otherSide, remaining, 1, 2, hull, hullPointCount);
			hullPointCount = Com_RecursivelyGrowHull(points, otherSide, remaining, 0, 1, hull, hullPointCount);
		}
	}
	return hullPointCount;
}

// 825D5620  universal/com_convexhull.cpp:275  Store 140302110
void Com_TranslatePoints(vec2_t *points, unsigned pointCount, const vec2_t translation)
{
	for (unsigned i = 0; i < pointCount; ++i)
	{
		points[i][0] += translation[0];
		points[i][1] += translation[1];
	}
}

// 825D5708  universal/com_convexhull.cpp:289  Store 140301740
unsigned Com_ConvexHull(vec2_t *points, unsigned pointCount, vec2_t *hull)
{
	unsigned pointOrder[64], hullOrder[64];
	iassert_at(296, pointCount >= 3 && pointCount <= 64);
	iassert_at(298, points != hull);

	vec2_t translation = { -points[0][0], -points[0][1] };
	Com_TranslatePoints(points, pointCount, translation);
	Com_InitialHull(points, pointOrder, pointCount, hullOrder);
	unsigned count = Com_GrowInitialHull(points, pointOrder, pointCount - 2, hullOrder);
	for (unsigned i = 0; i < count; ++i)
	{
		hull[i][0] = points[hullOrder[i]][0] - translation[0];
		hull[i][1] = points[hullOrder[i]][1] - translation[1];
	}
	return count;
}
