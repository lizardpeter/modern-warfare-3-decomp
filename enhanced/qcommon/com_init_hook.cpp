#include "enhanced/lifecycle.h"
#include "enhanced/gfx_vk.h"

void Com_Init(char *commandLine);

// Only WinMain's startup call is redirected. The original Com_Init and its
// setjmp/fatal-error path keep their original code and unwind records.
extern "C" void Enhanced_ComInit(char *commandLine)
{
	Enhanced_ChooseRenderer(commandLine);  // before anything starts the renderer
	Com_Init(commandLine);
	Enhanced_OnEngineReady();
}
