// cgame_mp/cg_ents_mp.cpp: the other entities' interpolation, in progress.
#include "cgame_mp/cg_local_mp.h"

// 822C5470 cgame_mp/cg_ents_mp.cpp:734  Store 140092050
// How far cg.time is between the two snapshots, for the entities drawn between them: (time - snap) / (next - snap),
// 0 when the snapshots share a time or cg.time is before the first. The Store build no longer keeps
// frameInterpolationError and doesn't clamp above 1 (the reference flags both). A demo jump puts it at 1.
void CG_SetFrameInterpolation(int localClientNum)
{
	(void)localClientNum;
	cg_s *cgameGlob = &cgArray[0];
	int delta = cgameGlob->nextSnap->serverTime - cgameGlob->snap->serverTime;
	if (!delta
	    || (cgameGlob->frameInterpolation = (float)(cgameGlob->time - cgameGlob->snap->serverTime) / (float)delta,
	        cgameGlob->frameInterpolation < 0.0f))
		cgameGlob->frameInterpolation = 0.0f;
	if (CL_Demo_GetJumpTimeFlag())
		cgameGlob->frameInterpolation = 1.0f;
}
