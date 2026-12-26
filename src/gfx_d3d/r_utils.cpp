// gfx_d3d/r_utils.cpp: colors for the Store's draw commands.
#include "gfx_d3d/r_rendercmds_2d.h"
#include <math.h>

static unsigned char ColorByte(float value)
{
	double rounded = floor(value * 255.0f + 0.5f);
	// CVTTSD2SI produces INT_MIN for NaN and for unrepresentable integers.
	if (!(rounded > 0 && rounded < 2147483648.0))
		return 0;
	return rounded >= 255 ? 255 : (unsigned char)rounded;
}

// 82787E60  gfx_d3d/r_utils.cpp:134  Store 140208CD0
void R_ConvertColorToBytes(const float *color, unsigned char *bytes)
{
	if (!color)
	{
		bytes[0] = bytes[1] = bytes[2] = bytes[3] = 255;
		return;
	}
	bytes[2] = ColorByte(color[0]);
	bytes[1] = ColorByte(color[1]);
	bytes[0] = ColorByte(color[2]);
	bytes[3] = ColorByte(color[3]);
}
