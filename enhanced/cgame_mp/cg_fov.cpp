// enhanced/cgame_mp/cg_fov.cpp: the field of view in MW2019's units (P0034).
//
// MW3's view FOV is cg_fov (the horizontal FOV at 4:3: TanHalfAngles makes tan(fovY/2) = 0.75 tan(cg_fov/2) and
// widens horizontally with the aspect ratio) times cg_fovScale; CG_CalcFov (14006EFD0) blends aiming down sights from
// cg_fov toward the weapon's zoom FOV before the scale, so the scale widens the sights as much as hip fire (MW2019's
// "Affected"). Aim assist and the vehicle camera read cg_fovScale too.
//
// One setting now: cg_fovMW2019, MW2019's number, the horizontal FOV at 16:9 (60-120). Each client frame, before
// anything reads them, cg_fovScale is set to what makes cg_fov x cg_fovScale that FOV:
//   fov at 4:3 = 2 atan(0.75 tan(fovMW2019 / 2)),   cg_fovScale = fov at 4:3 / cg_fov
// so hip fire is exactly the setting at any cg_fov (the menu's slider, 65-80, then only changes how far the sights
// zoom relative to it), and aiming down sights scales with it as it did with cg_fovScale. The default, 119.26, is the
// enhanced build's earlier default view (cg_fov 65 x cg_fovScale 1.6, P0026). cg_fovScale is derived: setting it by
// hand lasts until the next frame.
#include <math.h>

#include "qcommon/dvar.h"

extern const dvar_t *cg_fov;       // Store 1407E9568
extern const dvar_t *cg_fovScale;  // Store 1407E9578

const dvar_t *cg_fovMW2019;

#define FOV_MW2019_DEFAULT 119.262447f  // 2 atan(4/3 tan(104 / 2)): cg_fov 65 x cg_fovScale 1.6
#define FOV_SCALE_MIN 0.2f              // cg_fovScale's registered range
#define FOV_SCALE_MAX 2.0f

static const double DEG2RAD = 3.14159265358979323846 / 180.0;

// The 4:3 horizontal FOV (cg_fov's unit) with the same vertical FOV as `fov169` degrees horizontal at 16:9.
double CG_Fov43FromMW2019(double fov169)
{
	return 2.0 * atan(0.75 * tan(fov169 * DEG2RAD * 0.5)) / DEG2RAD;
}

void CG_SyncFovScale()
{
	if (!cg_fovMW2019)
		cg_fovMW2019 = Dvar_RegisterFloat("cg_fovMW2019", FOV_MW2019_DEFAULT, 60.0f, 120.0f, DVAR_ARCHIVE,
		                                  "Field of view in MW2019's units: the horizontal FOV at 16:9 (sets "
		                                  "cg_fovScale; aiming down sights scales with it)");
	if (!cg_fov || !cg_fovScale || !(cg_fov->current.value > 0.0f))
		return;
	float scale = (float)(CG_Fov43FromMW2019(cg_fovMW2019->current.value) / cg_fov->current.value);
	if (scale < FOV_SCALE_MIN)
		scale = FOV_SCALE_MIN;
	else if (scale > FOV_SCALE_MAX)
		scale = FOV_SCALE_MAX;
	if (cg_fovScale->current.value != scale)
		Dvar_SetFloat(cg_fovScale, scale);
}
