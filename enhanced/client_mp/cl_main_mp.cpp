// enhanced/client_mp/cl_main_mp.cpp: the fractional render time (P0032; B0027).
//
// Every game clock counts whole milliseconds: Com_Frame's msec, cls.realtime, cl.serverTime, cg.time. A frame that
// really starts 6.94 ms after the last (144 fps) advances them by 7, 7, 7, 6, ..., and everything drawn at cg.time
// moves by those uneven steps: judder at any frame rate that isn't a whole number of milliseconds (B0027). The integer
// clocks stay exactly as they are (commands, prediction and the protocol depend on them); presentation gets a render
// time beside them:
// - CL_RunOncePerClientFrame (the original body, unchanged) then measures, right after the frame wait, how far past
//   com_frameTime the frame really is, on P0032's microsecond clock (0..999 us): cls.realtime in microseconds;
// - T_r = cl.serverTime + that fraction. CL_SetCGameTime nudges cl.serverTime by a millisecond or two against the
//   snapshots, or holds it: a change of up to 10 ms is taken out of T_r and put back evenly over the next snapshot
//   interval, so T_r moves smoothly; a larger one (a reset) jumps. T_r never goes back by less than that.
// Who draws at T_r: the other entities (enhanced/cgame_mp/cg_ents_mp.cpp). The own view and the rest still draw at
// cg.time: later stages.
#include "client_mp/client_mp.h"
#include "enhanced/clock.h"
#include "enhanced/render_time.h"
#include "gfx_d3d/r_init.h"

extern int g_doLiveFrameHack;
extern int com_frameTime;
extern int old_com_frameTime;
void Live_Frame(int msec);
void IN_Frame();

static long long s_realtimeUs;  // cls.realtime in us, this frame's
static unsigned int s_frame;    // frames measured

// Store 1400CF880
void CG_SyncFovScale();  // enhanced/cgame_mp/cg_fov.cpp

void CL_RunOncePerClientFrame(int msec, float frametime_base)
{
	if (!g_doLiveFrameHack)
		g_doLiveFrameHack = 1;
	else
		Live_Frame(msec);
	if (!cls.gpuSyncedPrevFrame)
	{
		cls.gpuSyncedPrevFrame = true;
		R_SyncGpu(nullptr);
	}
	if (!cls.inputUpdatedPrevFrame)
		IN_Frame();
	cls.frametime_base = frametime_base;
	cls.frametime = msec;
	cls.gpuSyncedPrevFrame = false;
	unsigned int step = (unsigned int)(com_frameTime - old_com_frameTime);
	cls.inputUpdatedPrevFrame = false;
	cls.realtime += msec;
	frame_msec = step;
	if (!step)
		frame_msec = 1;
	else if (step > 200)
		frame_msec = 200;
	old_com_frameTime = com_frameTime;
	CG_SyncFovScale();  // P0034: cg_fovScale from cg_fovMW2019, before this frame reads it

	// P0032: how far past the integer frame time the frame really is
	long long past = Sys_Microseconds() - 1000LL * (unsigned int)com_frameTime;
	if (past < 0 || past > 100000000)
		past = 0;  // before it (shouldn't be), or com_frameTime wrapped against the clock
	if (past > 999)
		past = 999;
	s_realtimeUs = 1000LL * cls.realtime + past;
	++s_frame;
}

long long CL_RealtimeUs()
{
	return s_realtimeUs;
}

// T_r's state between frames
static struct
{
	bool valid;
	unsigned int frame;   // the frame T_r was computed for
	int serverTime;       // ... and cl.serverTime then
	long long realtimeUs;
	int offset;           // cl.serverTime - cls.realtime then
	double slew;          // ms taken out of T_r, going back to 0
	double slewPerMs;     // how fast, per ms of real time
	int snapTime;         // the newest snapshot seen, and the interval before it
	int snapInterval;
	double renderTime;
} s_rt;
static_assert(sizeof(s_rt) <= 96, "tests/enhanced/test_render_time.py carries 96 bytes");

double CL_RenderTime()
{
	clientActive_t *cl = CL_GetLocalClientGlobals(LOCAL_CLIENT_0);
	if (s_rt.valid && s_rt.frame == s_frame && s_rt.serverTime == cl->serverTime)
		return s_rt.renderTime;

	if (cl->snap.serverTime != s_rt.snapTime)
	{
		int interval = cl->snap.serverTime - s_rt.snapTime;
		s_rt.snapInterval = interval >= 1 && interval <= 500 ? interval : 50;
		s_rt.snapTime = cl->snap.serverTime;
	}
	int offset = cl->serverTime - cls.realtime;
	double fraction = (double)(s_realtimeUs - 1000LL * cls.realtime) / 1000.0;
	if (!s_rt.valid)
		s_rt.slew = 0.0;
	else
	{
		double elapsed = (double)(s_realtimeUs - s_rt.realtimeUs) / 1000.0;
		if (elapsed < 0.0)
			elapsed = 0.0;
		// the slew goes back to 0 at its rate
		double back = s_rt.slewPerMs * elapsed;
		s_rt.slew = s_rt.slew > 0.0 ? (s_rt.slew > back ? s_rt.slew - back : 0.0)
		                            : (-s_rt.slew > back ? s_rt.slew + back : 0.0);
		int correction = offset - s_rt.offset;
		if (correction)
		{
			if (correction >= -10 && correction <= 10)
			{
				s_rt.slew -= correction;
				s_rt.slewPerMs = (s_rt.slew < 0.0 ? -s_rt.slew : s_rt.slew) / (double)s_rt.snapInterval;
			}
			else
				s_rt.slew = 0.0;  // a reset: T_r jumps with cl.serverTime
		}
	}
	double renderTime = (double)cl->serverTime + fraction + s_rt.slew;
	if (s_rt.valid && renderTime < s_rt.renderTime && s_rt.renderTime - renderTime <= 10.0)
		renderTime = s_rt.renderTime;  // never back, short of a reset
	s_rt.valid = true;
	s_rt.frame = s_frame;
	s_rt.serverTime = cl->serverTime;
	s_rt.realtimeUs = s_realtimeUs;
	s_rt.offset = offset;
	s_rt.renderTime = renderTime;
	return renderTime;
}

double CL_RenderTimeOffset()
{
	if (!s_frame)
		return 0.0;
	clientActive_t *cl = CL_GetLocalClientGlobals(LOCAL_CLIENT_0);
	return CL_RenderTime() - (double)cl->serverTime;
}
