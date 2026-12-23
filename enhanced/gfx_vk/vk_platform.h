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
// The instance extension the window's surface needs, and the surface for a window (an HWND in the game).
const char *GfxVkPlatform_SurfaceExtension();
VkResult GfxVkPlatform_CreateSurface(VkInstance instance, void *window, VkSurfaceKHR *surface);
