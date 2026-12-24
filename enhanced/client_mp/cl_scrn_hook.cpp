// enhanced/client_mp/cl_scrn_hook.cpp: the frame rate (P0027) and the console (P0025) drawn over the frame.
//
// SCR_UpdateFrame (Store 1400D4750) has CL_DrawScreen inlined: while the renderer is up it draws the full-screen
// cgame and UI menus (CG_DrawFullScreenUI, then UI_RefreshFullscreen at 1400D489A), then ends the frame. The
// reference's CL_DrawScreen draws Con_DrawConsole right after those menus. The loader points that one call at this
// function (a call hook, tools/runtime_link.py CALL_HOOKS), which makes the same call and then draws cg_drawFPS's
// counter and the console, so they're over everything, menus included. The original UI_RefreshFullscreen and SCR_UpdateFrame keep their own code
// and unwind records. Before the menus are drawn, a changed name reaches the player (P0053) and a typed sensitivity m_sens (P0054); this file is built with unwind tables of its own.
#include "enhanced/console.h"
#include "enhanced/options_menu.h"
#include "enhanced/player_name.h"

void UI_RefreshFullscreen(int localClientNum);
void CG_DrawFPS();

extern "C" void Enhanced_UI_RefreshFullscreen(int localClientNum)
{
	OptionsMenu_Frame();
	PlayerName_Frame();
	UI_RefreshFullscreen(localClientNum);
	CG_DrawFPS();
	Con_DrawConsole(localClientNum);
}
