#include "gfx_d3d/rb_draw3d.h"
#include "qcommon/dvar.h"

extern const dvar_t *r_zfar;
extern float data_144425D08;  // dpvsGlob.cullDist

// 827303D0  gfx_d3d/r_dpvs.cpp:3973  Store 1401CC670
float R_GetFarPlaneDist()
{
	if (r_zfar->current.value != 0.0f)
		return r_zfar->current.value;
	return data_144425D08;
}
