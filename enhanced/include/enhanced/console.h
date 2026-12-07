// enhanced/console.h: the in-game console (P0025, enhanced/client_mp/cl_console.cpp).
//
// The Store build has no console: Con_ToggleConsole, the input field and Con_DrawConsole were left out, and nothing
// reads monkeytoy. The enhanced build brings one back: the key below Escape opens it, Enter runs a command or sets or
// shows a setting, Tab completes names. Everything runs on the game's main thread (its window procedure and
// SCR_UpdateFrame).
#pragma once

#include <windows.h>

// Whether the console is open (input goes to it, the mouse doesn't turn the view).
bool Con_IsOpen();

// Called by the game's subclassed window procedure (enhanced/win32/win_keytime.cpp) before the game's own: true when
// the console took the message, which then doesn't reach the game.
bool Con_WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

// Draws the console over everything else, if it's open (SCR_UpdateFrame, after the full-screen menus).
void Con_DrawConsole(int localClientNum);

// Adds a line (or several, split at '\n') to the console's output.
void Con_Print(const char *text);
