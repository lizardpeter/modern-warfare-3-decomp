// gfx_vk/vk_platform.h: the little the renderer needs from the operating system. One implementation for the game
// (vk_platform_win32.cpp); the renderer's own tests bring theirs (tests/vulkan).
#pragma once

#include "vk_api.h"

void *GfxVkPlatform_OpenLoader();                             // the Vulkan loader, or null
void *GfxVkPlatform_Symbol(void *library, const char *name);
void GfxVkPlatform_Log(const char *text);
[[noreturn]] void GfxVkPlatform_Fatal(const char *text);     // the renderer can't go on: says why and ends the process
unsigned int GfxVkPlatform_ThreadId();
void *GfxVkPlatform_Alloc(unsigned long long size);          // zeroed
void *GfxVkPlatform_Realloc(void *block, unsigned long long size);
void GfxVkPlatform_Free(void *block);
// A lock between threads, which waits asleep. All zeros: free. Not to be taken twice by one thread.
struct GfxVkMutex
{
	void *state[8];
};
void GfxVkPlatform_Lock(GfxVkMutex *mutex);
void GfxVkPlatform_Unlock(GfxVkMutex *mutex);
// A count threads wait for, asleep.
struct GfxVkSemaphore
{
	void *state[8];
};
bool GfxVkPlatform_CreateSemaphore(GfxVkSemaphore *semaphore);
void GfxVkPlatform_DestroySemaphore(GfxVkSemaphore *semaphore);
void GfxVkPlatform_Post(GfxVkSemaphore *semaphore, unsigned int count);
bool GfxVkPlatform_Wait(GfxVkSemaphore *semaphore, unsigned int milliseconds);  // false: the time ran out
// A thread that gives way to the game's: the lowest priority but idle, until it is hurried because a draw waits for it.
struct GfxVkThread
{
	void *state[4];
	void (*run)(void *argument);
	void *argument;
};
bool GfxVkPlatform_StartThread(GfxVkThread *thread, void (*run)(void *argument), void *argument);
void GfxVkPlatform_HurryThread(GfxVkThread *thread, bool hurry);
void GfxVkPlatform_JoinThread(GfxVkThread *thread);
unsigned int GfxVkPlatform_Processors();
double GfxVkPlatform_Milliseconds();                          // from any fixed point, to a microsecond or so
// The renderer's own files, in a folder of theirs beside the player's settings (players2\vulkan).
void *GfxVkPlatform_ReadFile(const char *name, unsigned long long most, unsigned long long *size);  // whole, to be freed; null: none, or over `most`
bool GfxVkPlatform_WriteFile(const char *name, const void *data, unsigned long long size);  // the old one stays until the new one is whole
// The instance extension the window's surface needs, and the surface for a window (an HWND in the game).
const char *GfxVkPlatform_SurfaceExtension();
VkResult GfxVkPlatform_CreateSurface(VkInstance instance, void *window, VkSurfaceKHR *surface);
