#include <windows.h>
#include "win32/win_threads.h"

// Store 1402898D0
void Sys_TempPriorityAtLeastNormalBegin(Sys_TempPriority *state)
{
	HANDLE thread = GetCurrentThread();
	state->threadHandle = thread;
	state->oldPriority = GetThreadPriority(thread);
	if (state->oldPriority < 0)
		SetThreadPriority(thread, 0);
}

// Store 140289910
void Sys_TempPriorityAtLeastNormalEnd(Sys_TempPriority *state)
{
	if (state->oldPriority < 0)
		SetThreadPriority(state->threadHandle, state->oldPriority);
}
