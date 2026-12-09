// win32/win_shared.cpp: the paths the file system starts from, and the game's clock.
//
// Store VAs (iw5mp_ship, records/names.tsv); the Xbox 360 reference has no Win32 layer.
#include "win32/win_local.h"

#define IW5_SOURCE "win32/win_shared.cpp"
#include "iw5_static.h"

extern "C" __declspec(dllimport) char *__cdecl _getcwd(char *buffer, int size);

extern char s_sysCwd[256];

// Store 14031D6E0
// The working directory: fs_basepath's default, and so fs_homepath's, where the game reads and writes its files
// (FS_InitFilesystem's dvars, 1403052A0).
const char *Sys_Cwd()
{
	_getcwd(s_sysCwd, 255);
	s_sysCwd[255] = 0;
	return s_sysCwd;
}

// Store 14033CFE0
// Milliseconds since the first call, from timeGetTime (1 ms steps: Sys_Init's timeBeginPeriod(1)). The first call
// also keeps the time-stamp counter's value then (sys_counterBase).
unsigned int Sys_Milliseconds()
{
	IW5_STATIC int sys_timeInitialized IW5_AT("Sys_Milliseconds", "initialized");

	if (!sys_timeInitialized)
	{
		sys_timeBase = (int)timeGetTime();
		sys_counterBase = __builtin_ia32_rdtsc();
		sys_timeInitialized = 1;
	}
	return timeGetTime() - (unsigned int)sys_timeBase;
}
