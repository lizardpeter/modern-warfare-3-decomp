// The game's full screen without Direct3D (window.h).
//
// Direct3D 9 changed the monitor's mode for a full screen device, minimised the window when the player switched to another
// one, and changed the mode again on the way back. Vulkan leaves all of that to the program. The mode is only changed when
// it differs from the desktop's, so at the desktop's own resolution and rate there is no switch at all. The window has no
// border and covers the monitor (R_InitHardware makes it so for this mode).

#include "window.h"

#include <string.h>

// Windows' own (wingdi.h, winuser.h), which the reconstruction doesn't have.
struct MonitorInfoEx
{
	MONITORINFO info;
	char device[32];
};
struct DevMode
{
	char unknown0[36];
	unsigned short dmSize;
	unsigned short dmDriverExtra;
	unsigned int dmFields;
	char unknown2C[0x68 - 0x2C];
	unsigned int dmBitsPerPel;
	unsigned int dmPelsWidth;
	unsigned int dmPelsHeight;
	unsigned int dmDisplayFlags;
	unsigned int dmDisplayFrequency;
	char unknown7C[156 - 0x7C];
};
static_assert(sizeof(DevMode) == 156 && __builtin_offsetof(DevMode, dmFields) == 40, "DEVMODEA");
extern "C" __declspec(dllimport) HMONITOR __stdcall MonitorFromWindow(HWND hwnd, DWORD flags);
extern "C" __declspec(dllimport) BOOL __stdcall EnumDisplaySettingsA(const char *device, DWORD mode, DevMode *out);
extern "C" __declspec(dllimport) long __stdcall ChangeDisplaySettingsExA(const char *device, DevMode *mode, HWND hwnd,
	DWORD flags, void *param);
extern "C" __declspec(dllimport) BOOL __stdcall SetWindowPos(HWND hwnd, HWND after, int x, int y, int width, int height,
	UINT flags);

enum Front { NEVER, YES, NO };  // whether the window is the one in front; NEVER: it hasn't been yet

static struct
{
	HWND hwnd;  // null: not full screen
	unsigned int width, height, hz;
	Front front;
	bool changed;  // the monitor shows our mode, not the desktop's
	char device[32];
} s_fullscreen;

static bool Monitor(HWND hwnd, MonitorInfoEx *info)
{
	info->info.cbSize = sizeof(*info);
	return GetMonitorInfoA(MonitorFromWindow(hwnd, 2), &info->info) != 0;  // MONITOR_DEFAULTTONEAREST
}

static bool CurrentMode(const char *device, DevMode *mode)
{
	memset(mode, 0, sizeof(*mode));
	mode->dmSize = sizeof(*mode);
	return EnumDisplaySettingsA(device, 0xFFFFFFFF, mode) != 0;  // ENUM_CURRENT_SETTINGS
}

bool VkWindow_DesktopSize(HWND hwnd, unsigned int *width, unsigned int *height)
{
	MonitorInfoEx info;
	DevMode mode;
	if (!Monitor(hwnd, &info) || !CurrentMode(info.device, &mode))
		return false;
	*width = mode.dmPelsWidth;
	*height = mode.dmPelsHeight;
	return true;
}

static void EnterMode()
{
	MonitorInfoEx info;
	DevMode mode;
	if (!Monitor(s_fullscreen.hwnd, &info))
		return;
	const bool size = !CurrentMode(info.device, &mode) || mode.dmPelsWidth != s_fullscreen.width
		|| mode.dmPelsHeight != s_fullscreen.height;
	const bool rate = s_fullscreen.hz && mode.dmDisplayFrequency != s_fullscreen.hz;
	if (size || rate)
	{
		mode.dmBitsPerPel = 32;
		mode.dmPelsWidth = s_fullscreen.width;
		mode.dmPelsHeight = s_fullscreen.height;
		mode.dmDisplayFrequency = s_fullscreen.hz;
		mode.dmFields = 0x40000 | 0x80000 | 0x100000 | (s_fullscreen.hz ? 0x400000 : 0);  // DM_BITSPERPEL, sizes, frequency
		// CDS_FULLSCREEN: not saved, and undone by Windows if the game ends without undoing it
		if (!ChangeDisplaySettingsExA(info.device, &mode, nullptr, 4, nullptr))
		{
			s_fullscreen.changed = true;
			memcpy(s_fullscreen.device, info.device, sizeof(s_fullscreen.device));
		}
		Monitor(s_fullscreen.hwnd, &info);  // where it lies now
	}
	// Over the whole monitor, whether or not it took the mode: presenting stretches. Not waiting for the window's thread,
	// which may be waiting for this one: SWP_ASYNCWINDOWPOS, SWP_NOACTIVATE. HWND_TOPMOST.
	const RECT *area = &info.info.rcMonitor;
	SetWindowPos(s_fullscreen.hwnd, (HWND)-1, area->left, area->top, area->right - area->left, area->bottom - area->top,
		0x4000 | 0x10);
}

static void LeaveMode()
{
	if (s_fullscreen.changed)
		ChangeDisplaySettingsExA(s_fullscreen.device, nullptr, nullptr, 0, nullptr);
	s_fullscreen.changed = false;
}

void VkWindow_SetFullscreen(HWND hwnd, unsigned int width, unsigned int height, unsigned int hz)
{
	LeaveMode();
	memset(&s_fullscreen, 0, sizeof(s_fullscreen));
	if (!width)
		return;
	s_fullscreen.hwnd = hwnd;
	s_fullscreen.width = width;
	s_fullscreen.height = height;
	s_fullscreen.hz = hz;
	EnterMode();
}

void VkWindow_Frame()
{
	if (!s_fullscreen.hwnd)
		return;
	const Front front = GetForegroundWindow() == s_fullscreen.hwnd ? YES : s_fullscreen.front == NEVER ? NEVER : NO;
	if (front == s_fullscreen.front)
		return;
	if (front == NO)
	{
		LeaveMode();
		PostMessageA(s_fullscreen.hwnd, 0x0112, 0xF020, 0);  // WM_SYSCOMMAND, SC_MINIMIZE
	}
	else if (s_fullscreen.front == NO)
	{
		EnterMode();
	}
	s_fullscreen.front = front;
}
