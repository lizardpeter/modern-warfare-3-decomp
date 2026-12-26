#include "gfx_d3d/rb_draw3d.h"
#include "qcommon/dvar.h"

#include <string.h>

extern const dvar_t *r_clear;
extern const dvar_t *r_clearColor;
extern const dvar_t *r_clearColor2;

// R_GetClearColor, 82788BF0  gfx_d3d/r_utils.cpp:505  Store 140208E80
// Fog takes precedence at a finite far plane. Otherwise r_clear selects a transparent,
// solid, alternating or fog clear. Fog stores blue first, whereas the dvar stores red first.
bool sub_140208E80(float *color, int clientIndex)
{
	float farPlane = R_GetFarPlaneDist();
	const unsigned char *fog = &data_144431D80[0x1EC + 0x150 * clientIndex];  // rg.fogSettings[clientIndex][2].color
	float density;
	memcpy(&density, fog + 8, sizeof(density));
	bool useFog = farPlane != 0.0f && density != 0.0f;
	const unsigned char *bytes = fog;
	if (!useFog)
	{
		int mode = r_clear->current.integer;
		if (mode == 0 || (mode == 1 && !developer->current.integer))
		{
			memset(color, 0, 4 * sizeof(float));
			return false;
		}
		useFog = mode == 4 && density != 0.0f;
		if (!useFog)
		{
			const dvar_t *clearColor = mode == 3 || !(Sys_Milliseconds() & 0x200) ? r_clearColor : r_clearColor2;
			bytes = clearColor->current.color;
		}
	}
	color[0] = bytes[useFog ? 2 : 0] * (1.0f / 255.0f);
	color[1] = bytes[1] * (1.0f / 255.0f);
	color[2] = bytes[useFog ? 0 : 2] * (1.0f / 255.0f);
	color[3] = 1.0f;
	return true;
}
