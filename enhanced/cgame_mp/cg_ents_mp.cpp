// enhanced/cgame_mp/cg_ents_mp.cpp: other entities drawn at the render time (P0032; B0027).
//
// The original CG_SetFrameInterpolation (src/cgame_mp/cg_ents_mp.cpp) places cg.time between the two snapshots in
// whole milliseconds, so other players and moving objects advance in the frame clock's uneven integer steps. Here the
// same blend is taken at the render time T_r (cg.time + CL_RenderTimeOffset(): the frame's fraction of a millisecond
// and the smoothing of CL_SetCGameTime's corrections). With no offset it is the original bit for bit; the rest
// (a zero span, below 0, a demo jump) is the original's.
#include "cgame_mp/cg_local_mp.h"
#include "enhanced/render_time.h"

// Store 140092050
void CG_SetFrameInterpolation(int localClientNum)
{
	(void)localClientNum;
	cg_s *cgameGlob = &cgArray[0];
	int delta = cgameGlob->nextSnap->serverTime - cgameGlob->snap->serverTime;
	if (!delta)
		cgameGlob->frameInterpolation = 0.0f;
	else
	{
		int since = cgameGlob->time - cgameGlob->snap->serverTime;
		double offset = CL_RenderTimeOffset();
		cgameGlob->frameInterpolation = offset == 0.0 ? (float)since / (float)delta
		                                              : (float)(((double)since + offset) / (double)delta);
		if (cgameGlob->frameInterpolation < 0.0f)
			cgameGlob->frameInterpolation = 0.0f;
	}
	if (CL_Demo_GetJumpTimeFlag())
		cgameGlob->frameInterpolation = 1.0f;
}
