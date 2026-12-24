// The renderer's operating-system side in the game: Win32. vulkan-1.dll is the loader the GPU driver installs; it is
// opened by name, nothing is added to or changed in the system.

#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "engine/window.h"
#include "vk_platform.h"

void *GfxVkPlatform_OpenLoader()
{
	return LoadLibraryA("vulkan-1.dll");
}

void *GfxVkPlatform_Symbol(void *library, const char *name)
{
	return (void *)GetProcAddress((HMODULE)library, name);
}

void GfxVkPlatform_Log(const char *text)
{
	OutputDebugStringA(text);
}

void GfxVkPlatform_Fatal(const char *text)
{
	// not Com_Error: that shuts the renderer down, and would wait for a GPU that is gone
	OutputDebugStringA(text);
	VkWindow_GiveBack();
	MessageBoxA(nullptr, text, "Modern Warfare 3: Vulkan", MB_ICONERROR | 0x50000);  // MB_SETFOREGROUND, MB_TOPMOST
	TerminateProcess(GetCurrentProcess(), 1);
	__builtin_trap();
}

unsigned int GfxVkPlatform_ThreadId()
{
	return GetCurrentThreadId();
}

void *GfxVkPlatform_Alloc(unsigned long long size)
{
	void *block = malloc(size);
	if (block)
		memset(block, 0, size);
	return block;
}

void *GfxVkPlatform_Realloc(void *block, unsigned long long size)
{
	return realloc(block, size);
}

void GfxVkPlatform_Free(void *block)
{
	free(block);
}

// Slim reader/writer locks (a pointer, zero when free), which the reconstruction's windows.h doesn't have.
extern "C" __declspec(dllimport) void __stdcall AcquireSRWLockExclusive(void **lock);
extern "C" __declspec(dllimport) void __stdcall ReleaseSRWLockExclusive(void **lock);

void GfxVkPlatform_Lock(GfxVkMutex *mutex)
{
	AcquireSRWLockExclusive(mutex->state);
}

void GfxVkPlatform_Unlock(GfxVkMutex *mutex)
{
	ReleaseSRWLockExclusive(mutex->state);
}

// ---- threads ------------------------------------------------------------------------------------------------
// What the reconstruction's windows.h doesn't declare.
WINBASEAPI HANDLE WINAPI CreateSemaphoreA(void *security, LONG initial, LONG most, const char *name);
struct GfxVkSystemInfo
{
	DWORD oemId, pageSize;
	void *lowest, *highest;
	unsigned long long activeProcessors;
	DWORD processors, processorType, allocationGranularity;
	unsigned short level, revision;
};
extern "C" __declspec(dllimport) void __stdcall GetSystemInfo(GfxVkSystemInfo *info);

bool GfxVkPlatform_CreateSemaphore(GfxVkSemaphore *semaphore)
{
	semaphore->state[0] = CreateSemaphoreA(nullptr, 0, 0x7FFFFFFF, nullptr);
	return semaphore->state[0] != nullptr;
}

void GfxVkPlatform_DestroySemaphore(GfxVkSemaphore *semaphore)
{
	if (semaphore->state[0])
		CloseHandle((HANDLE)semaphore->state[0]);
	semaphore->state[0] = nullptr;
}

void GfxVkPlatform_Post(GfxVkSemaphore *semaphore, unsigned int count)
{
	if (count)
		ReleaseSemaphore((HANDLE)semaphore->state[0], (LONG)count, nullptr);
}

bool GfxVkPlatform_Wait(GfxVkSemaphore *semaphore, unsigned int milliseconds)
{
	return WaitForSingleObject((HANDLE)semaphore->state[0], milliseconds) == 0;
}

enum { LOWEST = -2, NORMAL = 0 };  // THREAD_PRIORITY_

static DWORD WINAPI RunThread(void *argument)
{
	const GfxVkThread *thread = (const GfxVkThread *)argument;
	thread->run(thread->argument);
	return 0;
}

bool GfxVkPlatform_StartThread(GfxVkThread *thread, void (*run)(void *argument), void *argument)
{
	thread->run = run;
	thread->argument = argument;
	const HANDLE handle = CreateThread(nullptr, 0, RunThread, thread, 0, nullptr);
	thread->state[0] = handle;
	if (handle)
		SetThreadPriority(handle, LOWEST);
	return handle != nullptr;
}

void GfxVkPlatform_HurryThread(GfxVkThread *thread, bool hurry)
{
	SetThreadPriority((HANDLE)thread->state[0], hurry ? NORMAL : LOWEST);
}

void GfxVkPlatform_JoinThread(GfxVkThread *thread)
{
	WaitForSingleObject((HANDLE)thread->state[0], 0xFFFFFFFF);
	CloseHandle((HANDLE)thread->state[0]);
	thread->state[0] = nullptr;
}

unsigned int GfxVkPlatform_Processors()
{
	GfxVkSystemInfo info;
	GetSystemInfo(&info);
	return info.processors;
}

double GfxVkPlatform_Milliseconds()
{
	static double perCount;
	LARGE_INTEGER value;
	if (perCount == 0.0)
	{
		QueryPerformanceFrequency(&value);
		perCount = 1000.0 / (double)value.QuadPart;
	}
	QueryPerformanceCounter(&value);
	return (double)value.QuadPart * perCount;
}

// ---- files --------------------------------------------------------------------------------------------------
WINBASEAPI HANDLE WINAPI CreateFileA(const char *name, DWORD access, DWORD share, void *security, DWORD disposition,
	DWORD flags, HANDLE templ);
WINBASEAPI BOOL WINAPI ReadFile(HANDLE file, void *buffer, DWORD bytes, DWORD *read, void *overlapped);
WINBASEAPI DWORD WINAPI GetFileSize(HANDLE file, DWORD *high);
WINBASEAPI BOOL WINAPI CreateDirectoryA(const char *path, void *security);
WINBASEAPI BOOL WINAPI MoveFileExA(const char *from, const char *to, DWORD flags);
WINBASEAPI BOOL WINAPI DeleteFileA(const char *path);
const char *Sys_DefaultInstallPath();  // the game's folder, where players2\ is (P0020)

// The path of a file in players2\vulkan; the folder is made when `create`. False: too long.
static bool FilePath(char out[MAX_PATH], const char *name, const char *suffix, bool create)
{
	const char *const parts[] = {Sys_DefaultInstallPath(), "\\players2", "\\vulkan", "\\", name, suffix};
	size_t length = 0;
	for (size_t i = 0; i < sizeof(parts) / sizeof(parts[0]); i++)
	{
		const size_t size = strlen(parts[i]);
		if (length + size >= MAX_PATH)
			return false;
		memcpy(out + length, parts[i], size + 1);
		length += size;
		if (create && (i == 1 || i == 2))
			CreateDirectoryA(out, nullptr);
	}
	return true;
}

void *GfxVkPlatform_ReadFile(const char *name, unsigned long long most, unsigned long long *size)
{
	char path[MAX_PATH];
	if (!FilePath(path, name, "", false))
		return nullptr;
	const HANDLE file = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return nullptr;
	DWORD high = 0, read = 0;
	const DWORD length = GetFileSize(file, &high);
	void *data = !high && length && length <= most ? malloc(length) : nullptr;
	if (data && (!ReadFile(file, data, length, &read, nullptr) || read != length))
	{
		free(data);
		data = nullptr;
	}
	CloseHandle(file);
	*size = length;
	return data;
}

bool GfxVkPlatform_WriteFile(const char *name, const void *data, unsigned long long size)
{
	char path[MAX_PATH], temporary[MAX_PATH];
	if (size > 0x7FFFFFFF || !FilePath(path, name, "", true) || !FilePath(temporary, name, ".tmp", false))
		return false;
	const HANDLE file = CreateFileA(temporary, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
	if (file == INVALID_HANDLE_VALUE)
		return false;
	DWORD written = 0;
	const bool whole = WriteFile(file, data, (DWORD)size, &written, nullptr) && written == size;
	CloseHandle(file);
	if (whole && MoveFileExA(temporary, path, 1 | 8))  // MOVEFILE_REPLACE_EXISTING, _WRITE_THROUGH
		return true;
	DeleteFileA(temporary);
	return false;
}

const char *GfxVkPlatform_SurfaceExtension()
{
	return "VK_KHR_win32_surface";
}

// VK_KHR_win32_surface, declared here instead of through vulkan_win32.h (which wants the Windows SDK's types).
struct GfxVkWin32SurfaceCreateInfo
{
	VkStructureType sType;
	const void *pNext;
	VkFlags flags;
	HINSTANCE hinstance;
	HWND hwnd;
};
typedef VkResult (VKAPI_PTR *GfxVkCreateWin32Surface)(VkInstance, const GfxVkWin32SurfaceCreateInfo *,
	const VkAllocationCallbacks *, VkSurfaceKHR *);

VkResult GfxVkPlatform_CreateSurface(VkInstance instance, void *window, VkSurfaceKHR *surface)
{
	GfxVkCreateWin32Surface create = (GfxVkCreateWin32Surface)vk.GetInstanceProcAddr(instance,
		"vkCreateWin32SurfaceKHR");
	if (!create)
		return VK_ERROR_EXTENSION_NOT_PRESENT;
	GfxVkWin32SurfaceCreateInfo info;
	info.sType = (VkStructureType)1000009000;  // VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR
	info.pNext = nullptr;
	info.flags = 0;
	info.hinstance = (HINSTANCE)GetModuleHandleA(nullptr);
	info.hwnd = (HWND)window;
	return create(instance, &info, nullptr, surface);
}
