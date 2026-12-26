#pragma once

#include "universal/com_math.h"

// The Store translates points in place and writes the hull in the original coordinates.
// The reference requires 3..64 points and separate input and output arrays.
unsigned Com_ConvexHull(vec2_t *points, unsigned pointCount, vec2_t *hull);
