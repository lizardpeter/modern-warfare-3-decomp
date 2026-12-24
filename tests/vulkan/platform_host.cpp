// The renderer's operating-system side for its own tests on Linux (enhanced/gfx_vk/vk_platform.h): the system's
// Vulkan loader, and a headless surface (VK_EXT_headless_surface) where a test wants a swap chain without a window.
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include "vk_platform.h"

void *GfxVkPlatform_OpenLoader()
{
	return dlopen("libvulkan.so.1", RTLD_NOW);
}

// A test's own version of a function of the loader's (vkGetInstanceProcAddr is the only one asked for), or null.
void *(*hostVulkanSymbol)(const char *name, void *real);

void *GfxVkPlatform_Symbol(void *library, const char *name)
{
	void *real = dlsym(library, name);
	return hostVulkanSymbol ? hostVulkanSymbol(name, real) : real;
}

void GfxVkPlatform_Log(const char *text)
{
	fprintf(stderr, "gfx_vk: %s\n", text);
}

void GfxVkPlatform_Fatal(const char *text)
{
	fprintf(stderr, "gfx_vk: fatal: %s\n", text);
	fflush(nullptr);
	_exit(3);
}

unsigned int GfxVkPlatform_ThreadId()
{
	return (unsigned int)gettid();
}

void *GfxVkPlatform_Alloc(unsigned long long size)
{
	return calloc(1, size);
}

void *GfxVkPlatform_Realloc(void *block, unsigned long long size)
{
	return realloc(block, size);
}

void GfxVkPlatform_Free(void *block)
{
	free(block);
}

static_assert(sizeof(pthread_mutex_t) <= sizeof(GfxVkMutex), "GfxVkMutex");  // zeros are PTHREAD_MUTEX_INITIALIZER

void GfxVkPlatform_Lock(GfxVkMutex *mutex)
{
	pthread_mutex_lock((pthread_mutex_t *)mutex);
}

void GfxVkPlatform_Unlock(GfxVkMutex *mutex)
{
	pthread_mutex_unlock((pthread_mutex_t *)mutex);
}

const char *GfxVkPlatform_SurfaceExtension()
{
	return "VK_EXT_headless_surface";
}

VkResult GfxVkPlatform_CreateSurface(VkInstance instance, void *, VkSurfaceKHR *surface)
{
	PFN_vkCreateHeadlessSurfaceEXT create =
		(PFN_vkCreateHeadlessSurfaceEXT)vk.GetInstanceProcAddr(instance, "vkCreateHeadlessSurfaceEXT");
	if (!create)
		return VK_ERROR_EXTENSION_NOT_PRESENT;
	VkHeadlessSurfaceCreateInfoEXT info = {VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT};
	return create(instance, &info, nullptr, surface);
}
