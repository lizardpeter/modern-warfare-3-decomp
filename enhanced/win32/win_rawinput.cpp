// enhanced/win32/win_rawinput.cpp: raw mouse input (P0001; records/bugs.tsv B0001). From black-ops-2-decomp's P0002.
//
// The original turns the view by the Windows cursor's movement (GetCursorPos), after Windows' pointer speed and
// acceleration ("Enhance pointer precision") and clipped by the screen's edges, sampled once a frame. Here a thread
// of its own owns a message-only window registered for the mouse's raw input and adds every relative report, in
// device counts, to two 64-bit totals; IN_Frame takes what has been added since its last call. Nothing is lost
// between frames, nothing is rounded or accelerated, and the totals can't overflow however high the DPI. The late latch
// (P0049) reads the totals as the frame is submitted or drawn, without taking anything.
//
// Polling rates: each report is one WM_INPUT on this thread, never on the game's, so an 8 kHz mouse costs the game
// nothing. RIDEV_INPUTSINK keeps reports coming whichever window is in front; reports while the game isn't the
// foreground window are dropped, so alt-tabbing back doesn't turn the view by what the mouse did elsewhere.
#include "enhanced/camera_latch.h"
#include "enhanced/raw_input.h"

#include "win32/win_local.h"

static long long s_rawTotal[2];  // x and y; written by the raw input thread
static long long s_rawTaken[2];  // what of them IN_TakeRawMouse has given out; the game's thread's
static bool s_rawInputActive;
static unsigned int s_rawInputError;  // GetLastError() when registration failed
static bool s_rawInputTried;
static HANDLE s_rawInputReady;

// ---- the late latch (P0049) ----------------------------------------------------------------------------------------
static CameraLatchLive *s_live;  // read by the GPU; guarded by s_liveLock
static unsigned int s_liveSequence;
static int s_liveLock;           // between the raw input thread and the renderer's start and stop, never a frame

void CameraLatch_MouseNow(int *x, int *y)
{
	*x = (int)__atomic_load_n(&s_rawTotal[0], __ATOMIC_RELAXED);
	*y = (int)__atomic_load_n(&s_rawTotal[1], __ATOMIC_RELAXED);
}

static void LockLive()
{
	while (__atomic_exchange_n(&s_liveLock, 1, __ATOMIC_ACQUIRE))
		__builtin_ia32_pause();
}

static void UnlockLive()
{
	__atomic_store_n(&s_liveLock, 0, __ATOMIC_RELEASE);
}

static void WriteLive()
{
	typedef int Record __attribute__((vector_size(16)));
	int x, y;
	CameraLatch_MouseNow(&x, &y);
	const unsigned int sequence = ++s_liveSequence;
	const Record record = {x, y, (int)sequence, (int)CameraLatch_Check(x, y, sequence)};
	*(volatile Record *)s_live = record;  // one store
}

static void LatchReport()
{
	LockLive();
	if (s_live)
		WriteLive();
	UnlockLive();
}

void CameraLatch_SetLive(CameraLatchLive *record)
{
	LockLive();
	s_live = record;
	if (s_live)
		WriteLive();
	UnlockLive();
}

void IN_RawInputAdd(const RAWMOUSE *mouse)
{
	if (mouse->usFlags & MOUSE_MOVE_ABSOLUTE)
		return;
	__atomic_fetch_add(&s_rawTotal[0], (long long)mouse->lLastX, __ATOMIC_RELAXED);
	__atomic_fetch_add(&s_rawTotal[1], (long long)mouse->lLastY, __ATOMIC_RELAXED);
	LatchReport();
}

static int TakeRawAxis(int axis)
{
	const long long total = __atomic_load_n(&s_rawTotal[axis], __ATOMIC_RELAXED);
	const long long counts = total - s_rawTaken[axis];
	s_rawTaken[axis] = total;
	// a frame can't plausibly hold 2^31 counts; clamp rather than wrap
	return counts > 0x7FFFFFFF ? 0x7FFFFFFF : counts < -0x7FFFFFFF ? -0x7FFFFFFF : (int)counts;
}

void IN_TakeRawMouse(int *dx, int *dy)
{
	*dx = TakeRawAxis(0);
	*dy = TakeRawAxis(1);
}

void IN_TakenMouseTotals(int *x, int *y)
{
	*x = (int)s_rawTaken[0];
	*y = (int)s_rawTaken[1];
}

// WM_INPUT on the raw input thread's window (not static: tests/enhanced/test_mouse.py drives it)
LRESULT WINAPI IN_RawInputWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	if (msg == WM_INPUT)
	{
		RAWINPUT raw;
		UINT size = sizeof(raw);
		if (GetRawInputData((HRAWINPUT)lParam, RID_INPUT, &raw, &size, sizeof(RAWINPUTHEADER)) != (UINT)-1 &&
		    g_wv.hWnd && GetForegroundWindow() == g_wv.hWnd)
		{
			if (raw.header.dwType == RIM_TYPEMOUSE)
				IN_RawInputAdd(&raw.data.mouse);
			else if (raw.header.dwType == RIM_TYPEKEYBOARD)
				IN_RawKeyAdd(&raw.data.keyboard);  // its time only: the key itself still reaches the game's window
		}
	}
	return DefWindowProcA(hWnd, msg, wParam, lParam);  // also frees the WM_INPUT data
}

static DWORD WINAPI IN_RawInputThread(void *)
{
	WNDCLASSA wc = {};
	wc.lpfnWndProc = IN_RawInputWndProc;
	wc.hInstance = GetModuleHandleA(nullptr);
	wc.lpszClassName = "IW5RawInput";
	RegisterClassA(&wc);
	HWND hWnd = CreateWindowExA(0, wc.lpszClassName, "", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, wc.hInstance, nullptr);

	RAWINPUTDEVICE device;
	device.usUsagePage = HID_USAGE_PAGE_GENERIC;
	device.usUsage = HID_USAGE_GENERIC_MOUSE;
	device.dwFlags = RIDEV_INPUTSINK;
	device.hwndTarget = hWnd;
	s_rawInputActive = hWnd && RegisterRawInputDevices(&device, 1, sizeof(device));
	if (!s_rawInputActive)
		s_rawInputError = GetLastError();
	// the keyboard too, for its changes' times (P0024); without it keys keep the messages' times, on the game's clock
	device.usUsage = HID_USAGE_GENERIC_KEYBOARD;
	if (s_rawInputActive)
		RegisterRawInputDevices(&device, 1, sizeof(device));
	SetEvent(s_rawInputReady);
	if (!s_rawInputActive)
		return 1;

	MSG msg;
	while (GetMessageA(&msg, nullptr, 0, 0) > 0)
		DispatchMessageA(&msg);
	return 0;
}

bool IN_StartRawInput()
{
	if (s_rawInputTried)
		return s_rawInputActive;
	s_rawInputTried = true;
	// keep the game's 1 ms timer while its window is minimized or covered: Windows 11 drops it for such windows
	// otherwise. Fails harmlessly before Windows 11.
	PROCESS_POWER_THROTTLING_STATE throttling = {PROCESS_POWER_THROTTLING_CURRENT_VERSION,
	                                             PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION, 0};
	SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &throttling, sizeof(throttling));
	s_rawInputReady = CreateEventA(nullptr, TRUE, FALSE, nullptr);
	if (!s_rawInputReady)
	{
		s_rawInputError = GetLastError();
		return false;
	}
	HANDLE thread = CreateThread(nullptr, 0, IN_RawInputThread, nullptr, 0, nullptr);
	if (!thread)
	{
		s_rawInputError = GetLastError();
		CloseHandle(s_rawInputReady);
		s_rawInputReady = nullptr;
		return false;
	}
	// above the game's threads, so a burst of reports is taken as it comes (the thread mostly sleeps in GetMessage)
	SetThreadPriority(thread, THREAD_PRIORITY_HIGHEST);
	WaitForSingleObject(s_rawInputReady, INFINITE);
	CloseHandle(thread);
	CloseHandle(s_rawInputReady);
	return s_rawInputActive;
}

unsigned int IN_RawInputError()
{
	return s_rawInputError;
}
