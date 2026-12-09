// win32/win_local.h, as far as the reconstruction needs it. The PC layer has no reference build: names and layouts
// are black-ops-2-decomp's, which the Store build's accesses match (docs/store-build.md, Mouse input).
#pragma once

#include <windows.h>

#include "qcommon/dvar.h"

struct WinVars_t
{
	HINSTANCE reflib_library;
	int reflib_active;
	HWND hWnd;
	HINSTANCE hInstance;
	int activeApp;
	int isMinimized;
	int recenterMouse;  // the last CL_MouseEvent wanted the cursor centred (gameplay, not a menu)
	HHOOK lowLevelKeyboardHook;
	unsigned int sysMsgTime;  // the time Win_GetEvent gives the events the window procedure queues (MSG.time)
};
static_assert(__builtin_offsetof(WinVars_t, hWnd) == 0x10, "WinVars_t::hWnd (Store g_wv 148A8D6D0: hWnd at 148A8D6E0)");
static_assert(__builtin_offsetof(WinVars_t, recenterMouse) == 0x28, "WinVars_t::recenterMouse (148A8D6F8)");
static_assert(__builtin_offsetof(WinVars_t, sysMsgTime) == 0x38, "WinVars_t::sysMsgTime (Win_GetEvent 14033AE00 sets 148A8D708)");
extern WinVars_t g_wv;

struct WinMouseVars_t
{
	int oldButtonState;
	POINT oldPos;           // the cursor's screen position at the last read
	bool mouseActive;       // the game window has the mouse
	bool mouseInitialized;  // in_mouse was set at startup
};
extern WinMouseVars_t s_wmv;
extern int s_wantMouse;  // IN_ActivateMouse's argument, kept for IN_Frame (148A8048C)
extern int window_center_x;
extern int window_center_y;
extern const dvar_t *in_mouse;

bool Dvar_GetBool(const char *dvarName);

void IN_ShowSystemCursor(int show);
void IN_Frame();

// The game's clock (win32/win_shared.cpp): milliseconds since its first read
extern int sys_timeBase;                       // timeGetTime() at the first read
extern unsigned long long sys_counterBase;     // the time-stamp counter at the first read
unsigned int Sys_Milliseconds();  // its "initialized" flag is a static of its own (148A8CD5C)
