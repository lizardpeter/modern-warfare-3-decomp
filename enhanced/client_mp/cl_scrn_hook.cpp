// enhanced/client_mp/cl_scrn_hook.cpp: the console drawn over the frame (P0025).
//
// SCR_UpdateFrame (Store 1400D4750) has CL_DrawScreen inlined: while the renderer is up it draws the full-screen
// cgame and UI menus (CG_DrawFullScreenUI, then UI_RefreshFullscreen at 1400D489A), then ends the frame. The
// reference's CL_DrawScreen draws Con_DrawConsole right after those menus. The loader points that one call at this
// function (a call hook, tools/runtime_link.py CALL_HOOKS), which makes the same call and then draws the console, so
// it is over everything, menus included. The original UI_RefreshFullscreen and SCR_UpdateFrame keep their own code
// and unwind records; this file is built with unwind tables of its own.
#include "enhanced/console.h"

void UI_RefreshFullscreen(int localClientNum);

extern "C" void Enhanced_UI_RefreshFullscreen(int localClientNum)
{
	UI_RefreshFullscreen(localClientNum);
	Con_DrawConsole(localClientNum);
}
