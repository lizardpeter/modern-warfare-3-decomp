// The game's full screen without Direct3D (window.cpp).
#pragma once

#include <windows.h>

// Where a window for r_displayMode 0 or 1 goes: over the monitor vid_xpos and vid_ypos lie on, whose modes and size the
// settings are for. (R_SetWndParms gives a window without a border the primary monitor's corner: bugs.tsv B0053.)
void VkWindow_Place(int *x, int *y);
// The renderer starts again in another window (vid_restart): when the one that goes was in front, the new one comes to the
// front, not whatever window Windows puts there in between.
void VkWindow_Ends(HWND hwnd);
void VkWindow_Made(HWND hwnd);
// r_displayMode 0 on this window, or not any more (width 0): while the window is in front, the monitor shows
// width x height at hz (0: as it is) and belongs to the game alone where the driver can do that; the desktop's own mode
// while it isn't. The desktop's mode comes back with width 0. The window's thread's.
void VkWindow_SetFullscreen(HWND hwnd, unsigned int width, unsigned int height, unsigned int hz);
// Whether VkWindow_Update has something to do. Each frame, on the window's thread.
bool VkWindow_NeedsUpdate();
// Takes the monitor, or gives it back and minimises, as Direct3D did when another window came to the front or this one
// again. On the window's thread, while no other thread uses the renderer.
void VkWindow_Update();
// Each frame, on the window's thread: the place kept for the next start isn't a minimised window's.
void VkWindow_KeepPlace(HWND hwnd);
// The game is about to show a message box: the monitor gets the desktop's mode, and the game's window leaves the screen.
// Any thread's; waits for none.
void VkWindow_GiveBack();
// The size of the monitor's current mode; false when Windows doesn't say.
bool VkWindow_DesktopSize(HWND hwnd, unsigned int *width, unsigned int *height);
// Waits for an event another thread sets, answering what is sent to this thread's windows meanwhile: the render thread may
// be inside a driver that waits for such an answer.
void VkWindow_Wait(HANDLE event);
// Only answers.
void VkWindow_AnswerMessages();
