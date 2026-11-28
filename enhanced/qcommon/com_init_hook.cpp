#include "enhanced/lifecycle.h"

void Com_Init(char *commandLine);

// Only WinMain's startup call is redirected. The original Com_Init and its
// setjmp/fatal-error path keep their original code and unwind records.
extern "C" void Enhanced_ComInit(char *commandLine)
{
	Com_Init(commandLine);
	Enhanced_OnEngineReady();
}
