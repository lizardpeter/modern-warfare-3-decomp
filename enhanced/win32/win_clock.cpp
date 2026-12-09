// enhanced/win32/win_clock.cpp: the game's clock from the performance counter (P0032; B0027).
//
// The original Sys_Milliseconds (src/win32/win_shared.cpp) is timeGetTime since its first call: whole milliseconds,
// unrelated to the performance counter that P0022's frame cadence runs on, and with nothing finer to offer. Here one
// counter is under everything: Sys_Microseconds counts the performance counter from its first read, and
// Sys_Milliseconds is its floor in milliseconds, the same integer meaning from the same start. The first call still
// sets the original's bases (sys_timeBase, sys_counterBase, the flag) exactly as before, for whatever else reads them.
// Every game millisecond (Com_Frame, R_SyncGpu, the timers, P0024's key times) now comes from the same counter as the
// fraction P0032's render time adds to them (enhanced/client_mp/cl_main_mp.cpp).
#include <windows.h>

#include "enhanced/clock.h"
#include "win32/win_local.h"

#define IW5_SOURCE "win32/win_shared.cpp"
#include "iw5_static.h"

IW5_STATIC int sys_timeInitialized IW5_AT("Sys_Milliseconds", "initialized");

static long long s_clockFrequency;
static long long s_clockBase;
static volatile long s_clockState;  // 0: not read, 1: being set, 2: set

static long long Sys_QpcNow()
{
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	return now.QuadPart;
}

long long Sys_Microseconds()
{
	if (__atomic_load_n(&s_clockState, __ATOMIC_ACQUIRE) != 2)
	{
		long expected = 0;
		if (__atomic_compare_exchange_n(&s_clockState, &expected, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
		{
			LARGE_INTEGER frequency;
			QueryPerformanceFrequency(&frequency);
			s_clockFrequency = frequency.QuadPart > 0 ? frequency.QuadPart : 1;
			s_clockBase = Sys_QpcNow();
			__atomic_store_n(&s_clockState, 2, __ATOMIC_RELEASE);
		}
		else
		{
			while (__atomic_load_n(&s_clockState, __ATOMIC_ACQUIRE) != 2)
				__builtin_ia32_pause();
		}
	}
	long long ticks = Sys_QpcNow() - s_clockBase;
	if (ticks < 0)
		ticks = 0;
	// split so ticks * 10^6 can't overflow for any frequency
	return ticks / s_clockFrequency * 1000000 + ticks % s_clockFrequency * 1000000 / s_clockFrequency;
}

// Store 14033CFE0
unsigned int Sys_Milliseconds()
{
	if (!sys_timeInitialized)
	{
		sys_timeBase = (int)timeGetTime();
		sys_counterBase = __builtin_ia32_rdtsc();
		Sys_Microseconds();  // the clock starts with the game's first read
		sys_timeInitialized = 1;
	}
	return (unsigned int)(Sys_Microseconds() / 1000);
}

bool Sys_MillisecondsIfStarted(int *ms)
{
	if (!sys_timeInitialized)
		return false;
	*ms = (int)(unsigned int)(Sys_Microseconds() / 1000);
	return true;
}
