// The game's full screen without Direct3D (window.cpp).
#pragma once

#include <windows.h>

// r_displayMode 0 on this window, or not any more (width 0): the monitor shows width x height at hz (0: as it is) while the
// window is in front, and the desktop's own mode while it isn't. The desktop's mode comes back with width 0.
void VkWindow_SetFullscreen(HWND hwnd, unsigned int width, unsigned int height, unsigned int hz);
// Each frame, on the thread that presents: what Direct3D did when another window came to the front, or this one again.
void VkWindow_Frame();
// The size of the monitor's current mode; false when Windows doesn't say.
bool VkWindow_DesktopSize(HWND hwnd, unsigned int *width, unsigned int *height);
