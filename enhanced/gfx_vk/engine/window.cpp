// The game's full screen without Direct3D (window.h).
//
// Direct3D 9 took the monitor for a full screen device, changed its mode, minimised the window when the player switched to
// another one, and did it all again on the way back. Vulkan leaves this to the program. The mode is only changed when it
// differs from the desktop's, so at the desktop's own resolution and rate there is no switch at all. The window has no
// border and covers the monitor. Where the driver has VK_EXT_full_screen_exclusive the monitor is the game's alone
// (vk_present.h); elsewhere the window merely covers it, and Windows shows it as it shows any window of that size.
//
// Everything here that a window's thread has to answer for is done on that thread, the game's main one, while the render
// thread is idle (Vk_R_CheckLostDevice, where the original reset a lost device): neither can then wait for the other.

#include "window.h"

#include <string.h>

#include "engine.h"
#include "qcommon/dvar.h"
#include "vk_platform.h"
#include "vk_present.h"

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
WINUSERAPI HMONITOR WINAPI MonitorFromWindow(HWND hwnd, DWORD flags);
WINUSERAPI BOOL WINAPI EnumDisplaySettingsA(const char *device, DWORD mode, DevMode *out);
WINUSERAPI long WINAPI ChangeDisplaySettingsExA(const char *device, DevMode *mode, HWND hwnd,
	DWORD flags, void *param);
WINUSERAPI BOOL WINAPI SetWindowPos(HWND hwnd, HWND after, int x, int y, int width, int height,
	UINT flags);
WINUSERAPI BOOL WINAPI SetForegroundWindow(HWND hwnd);
WINUSERAPI BOOL WINAPI IsIconic(HWND hwnd);
WINUSERAPI BOOL WINAPI ShowWindowAsync(HWND hwnd, int command);
WINUSERAPI DWORD WINAPI MsgWaitForMultipleObjects(DWORD count, const HANDLE *handles, BOOL all,
	DWORD milliseconds, DWORD wakeMask);

int Dvar_GetInt(const char *dvarName);
void Dvar_SetInt(const dvar_t *dvar, int value);
bool Sys_IsMainThread();
int Com_sprintf(char *dest, int size, const char *format, ...);

enum
{
	TAKE_TRIES = 20,        // the monitor may not be there for the taking right after the switch to the game:
	TAKE_EVERY = 100,       // so often, milliseconds apart, before the window merely covers it
	SENT_MESSAGES = 0x40,   // QS_SENDMESSAGE
};

static struct
{
	HWND hwnd;               // null: not full screen
	unsigned int width, height, hz;
	bool entered;            // the monitor is the game's, one way or the other
	HMONITOR monitor;        // entered on
	bool changed;            // `device` shows our mode, not the desktop's
	char device[32];
	int tries;               // still to be made to take the monitor for the game alone
	DWORD tried;             // when the last was
	bool toldExclusive, toldCovering;
} s_fullscreen;

static bool Monitor(HMONITOR monitor, MonitorInfoEx *info)
{
	info->info.cbSize = sizeof(*info);
	return GetMonitorInfoA(monitor, &info->info) != 0;
}

static HMONITOR MonitorOf(HWND hwnd)
{
	return MonitorFromWindow(hwnd, 2);  // MONITOR_DEFAULTTONEAREST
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
	if (!Monitor(MonitorOf(hwnd), &info) || !CurrentMode(info.device, &mode))
		return false;
	*width = mode.dmPelsWidth;
	*height = mode.dmPelsHeight;
	return true;
}

void VkWindow_Place(int *x, int *y)
{
	const POINT point = {Dvar_GetInt("vid_xpos"), Dvar_GetInt("vid_ypos")};
	MonitorInfoEx info;
	if (!Monitor(MonitorFromPoint(point, MONITOR_DEFAULTTOPRIMARY), &info))
		return;
	*x = info.info.rcMonitor.left;
	*y = info.info.rcMonitor.top;
}

static bool s_wasInFront;

void VkWindow_Ends(HWND hwnd)
{
	s_wasInFront = GetForegroundWindow() == hwnd;
}

void VkWindow_Made(HWND hwnd)
{
	if (s_wasInFront)
		SetForegroundWindow(hwnd);
	s_wasInFront = false;
}

// The monitor in the game's mode and the window over all of it, whether or not it took the mode: presenting stretches.
static void EnterMode()
{
	MonitorInfoEx info;
	DevMode mode;
	if (!Monitor(s_fullscreen.monitor, &info))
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
		else
		{
			char text[128];
			Com_sprintf(text, sizeof(text), "full screen: the monitor didn't take %ux%u at %u Hz", s_fullscreen.width,
				s_fullscreen.height, s_fullscreen.hz);
			GfxVkPlatform_Log(text);
		}
		Monitor(s_fullscreen.monitor, &info);  // where it lies now
	}
	// In front of the others but not topmost, as the window is made: a foreground window that covers its monitor covers the
	// taskbar too, and a message box must be able to cover the game.
	const RECT *area = &info.info.rcMonitor;
	SetWindowPos(s_fullscreen.hwnd, (HWND)-2, area->left, area->top, area->right - area->left, area->bottom - area->top,
		0x10);  // HWND_NOTOPMOST, SWP_NOACTIVATE
}

static void LeaveMode()
{
	if (s_fullscreen.changed)
		ChangeDisplaySettingsExA(s_fullscreen.device, nullptr, nullptr, 0, nullptr);
	s_fullscreen.changed = false;
}

static void Say(bool exclusive)
{
	bool *told = exclusive ? &s_fullscreen.toldExclusive : &s_fullscreen.toldCovering;
	if (*told)
		return;
	*told = true;
	GfxVkPlatform_Log(exclusive ? "full screen: exclusive, the monitor is the game's alone"
		: GfxVkPresent_HasExclusive() ? "full screen: the driver refuses exclusive full screen; a window over the monitor"
		: "full screen: the driver has no exclusive full screen; a window over the monitor");
}

// One try to have the monitor for the game alone. When none is left the window covers it.
static void Take()
{
	s_fullscreen.tried = GetTickCount();
	if (GfxVkPresent_TakeMonitor())
	{
		s_fullscreen.tries = 0;
		Say(true);
		return;
	}
	if (GfxVkPresent_MadeExclusive() && --s_fullscreen.tries > 0)
		return;  // shown as any window meanwhile
	s_fullscreen.tries = 0;
	Say(false);
	if (GfxVkPresent_MadeExclusive())
	{
		GfxVkPresent_SetExclusive(nullptr);
		VkRenderer_RemakeSwapChain();
	}
}

static void Enter()
{
	s_fullscreen.monitor = MonitorOf(s_fullscreen.hwnd);
	EnterMode();
	s_fullscreen.entered = true;
	s_fullscreen.tries = TAKE_TRIES;
	GfxVkPresent_SetExclusive(s_fullscreen.monitor);
	VkRenderer_RemakeSwapChain();
	Take();
}

static void Leave()
{
	GfxVkPresent_GiveMonitor();
	GfxVkPresent_SetExclusive(nullptr);
	LeaveMode();
	s_fullscreen.entered = false;
}

void VkWindow_SetFullscreen(HWND hwnd, unsigned int width, unsigned int height, unsigned int hz)
{
	if (s_fullscreen.hwnd)
		Leave();
	s_fullscreen.hwnd = width ? hwnd : nullptr;
	s_fullscreen.width = width;
	s_fullscreen.height = height;
	s_fullscreen.hz = hz;
}

static bool InFront()
{
	return GetForegroundWindow() == s_fullscreen.hwnd && !IsIconic(s_fullscreen.hwnd);
}

// The swap chain is this thread's to make again: the driver took the monitor away, or it or the surface changed.
static bool Lost()
{
	return GfxVkPresent_MadeExclusive() && (__atomic_load_n(&gfxVk.swap.stale, __ATOMIC_ACQUIRE)
		|| (!s_fullscreen.tries && !GfxVkPresent_HoldsMonitor()));
}

// Something is to be tried, and not only just was.
static bool Due()
{
	return (s_fullscreen.tries || Lost()) && GetTickCount() - s_fullscreen.tried >= TAKE_EVERY;
}

bool VkWindow_NeedsUpdate()
{
	if (!s_fullscreen.hwnd)
		return false;
	const bool front = InFront();
	return front != s_fullscreen.entered
		|| (front && (MonitorOf(s_fullscreen.hwnd) != s_fullscreen.monitor || Due()));
}

void VkWindow_Update()
{
	if (!s_fullscreen.hwnd)
		return;
	const bool front = InFront();
	if (front && s_fullscreen.entered && MonitorOf(s_fullscreen.hwnd) == s_fullscreen.monitor)
	{
		if (Due() && Lost())
			Enter();
		else if (Due())
			Take();
	}
	else if (front)
	{
		if (s_fullscreen.entered)
			Leave();  // moved to another monitor (Windows+Shift+arrow): the first gets its mode back
		Enter();
	}
	else if (s_fullscreen.entered)
	{
		Leave();
		if (!IsIconic(s_fullscreen.hwnd))
			ShowWindow(s_fullscreen.hwnd, 7);  // SW_SHOWMINNOACTIVE: the window the player went to stays in front
		gfxVk.swap.stale = true;  // nothing is shown until the way back
	}
}

// Windows puts a minimised window at -32000, and the game keeps where its window is moved to for the next start
// (bugs.tsv B0064): what it was before stays.
void VkWindow_KeepPlace(HWND hwnd)
{
	static const dvar_t *x, *y;
	static int keptX, keptY;
	static bool kept;
	if (!x || !y)
	{
		x = Dvar_FindMalleableVar("vid_xpos");
		y = Dvar_FindMalleableVar("vid_ypos");
		if (!x || !y)
			return;
	}
	if (!IsIconic(hwnd))
	{
		keptX = x->current.integer;
		keptY = y->current.integer;
		kept = true;
	}
	else if (kept && (x->current.integer != keptX || y->current.integer != keptY))
	{
		Dvar_SetInt(x, keptX);
		Dvar_SetInt(y, keptY);
	}
}

void VkWindow_GiveBack()
{
	LeaveMode();
	if (s_fullscreen.hwnd)
		ShowWindowAsync(s_fullscreen.hwnd, 0);  // SW_HIDE; a driver that holds the monitor for the window gives it up
}

void VkWindow_AnswerMessages()
{
	MSG message;
	if (Sys_IsMainThread())
		PeekMessageA(&message, nullptr, 0, 0, SENT_MESSAGES << 16);  // PM_NOREMOVE | PM_QS_SENDMESSAGE: only calls the windows
}

void VkWindow_Wait(HANDLE event)
{
	if (!Sys_IsMainThread())
	{
		WaitForSingleObject(event, INFINITE);
		return;
	}
	while (MsgWaitForMultipleObjects(1, &event, FALSE, INFINITE, SENT_MESSAGES) == 1)
		VkWindow_AnswerMessages();
}
