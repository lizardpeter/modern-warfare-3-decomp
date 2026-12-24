// The renderer's operating-system side for its own tests on Linux (enhanced/gfx_vk/vk_platform.h): the system's
// Vulkan loader, and a headless surface (VK_EXT_headless_surface) where a test wants a swap chain without a window.
#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "vk_platform.h"

void *GfxVkPlatform_OpenLoader()
{
	return dlopen("libvulkan.so.1", RTLD_NOW);
}

// A test's stand-in driver: given the loader's vkGetInstanceProcAddr, the one the renderer gets. Null: the loader's own.
PFN_vkGetInstanceProcAddr (*hostStandIn)(PFN_vkGetInstanceProcAddr real);

void *GfxVkPlatform_Symbol(void *library, const char *name)
{
	void *symbol = dlsym(library, name);
	return hostStandIn && !strcmp(name, "vkGetInstanceProcAddr") ? (void *)hostStandIn((PFN_vkGetInstanceProcAddr)symbol) : symbol;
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

unsigned int hostAllocDelay;  // microseconds every allocation takes on top: threads then meet where they allocate

void *GfxVkPlatform_Alloc(unsigned long long size)
{
	if (hostAllocDelay)
		usleep(hostAllocDelay);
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

static_assert(sizeof(sem_t) <= sizeof(GfxVkSemaphore), "GfxVkSemaphore");

bool GfxVkPlatform_CreateSemaphore(GfxVkSemaphore *semaphore)
{
	return !sem_init((sem_t *)semaphore, 0, 0);
}

void GfxVkPlatform_DestroySemaphore(GfxVkSemaphore *semaphore)
{
	sem_destroy((sem_t *)semaphore);
}

void GfxVkPlatform_Post(GfxVkSemaphore *semaphore, unsigned int count)
{
	while (count--)
		sem_post((sem_t *)semaphore);
}

bool GfxVkPlatform_Wait(GfxVkSemaphore *semaphore, unsigned int milliseconds)
{
	timespec until;
	clock_gettime(CLOCK_REALTIME, &until);
	const long nanoseconds = until.tv_nsec + (long)(milliseconds % 1000) * 1000000;
	until.tv_sec += milliseconds / 1000 + nanoseconds / 1000000000;
	until.tv_nsec = nanoseconds % 1000000000;
	int result;
	while ((result = sem_timedwait((sem_t *)semaphore, &until)) && errno == EINTR)
		;
	return !result;
}

unsigned int hostHurries;  // how often a thread was hurried

static void *RunThread(void *argument)
{
	const GfxVkThread *thread = (const GfxVkThread *)argument;
	thread->run(thread->argument);
	return nullptr;
}

bool GfxVkPlatform_StartThread(GfxVkThread *thread, void (*run)(void *argument), void *argument)
{
	thread->run = run;
	thread->argument = argument;
	pthread_t handle;
	if (pthread_create(&handle, nullptr, RunThread, thread))
		return false;
	thread->state[0] = (void *)handle;
	return true;
}

void GfxVkPlatform_HurryThread(GfxVkThread *, bool hurry)
{
	hostHurries += hurry;
}

void GfxVkPlatform_JoinThread(GfxVkThread *thread)
{
	pthread_join((pthread_t)thread->state[0], nullptr);
}

unsigned int GfxVkPlatform_Processors()
{
	return (unsigned int)sysconf(_SC_NPROCESSORS_ONLN);
}

double GfxVkPlatform_Milliseconds()
{
	timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	return (double)now.tv_sec * 1000.0 + (double)now.tv_nsec / 1000000.0;
}

const char *hostFolder;  // where the renderer's files are; null: nowhere, nothing is read or kept

static bool FilePath(char *out, size_t size, const char *name, const char *suffix)
{
	return hostFolder && (size_t)snprintf(out, size, "%s/%s%s", hostFolder, name, suffix) < size;
}

void *GfxVkPlatform_ReadFile(const char *name, unsigned long long most, unsigned long long *size)
{
	char path[512];
	FILE *file = FilePath(path, sizeof(path), name, "") ? fopen(path, "rb") : nullptr;
	struct stat status;
	if (!file)
		return nullptr;
	void *data = nullptr;
	if (!fstat(fileno(file), &status) && status.st_size && (unsigned long long)status.st_size <= most)
	{
		*size = (unsigned long long)status.st_size;
		data = malloc(*size);
		if (fread(data, 1, *size, file) != *size)
		{
			free(data);
			data = nullptr;
		}
	}
	fclose(file);
	return data;
}

bool GfxVkPlatform_WriteFile(const char *name, const void *data, unsigned long long size)
{
	char path[512], temporary[512];
	if (!FilePath(path, sizeof(path), name, "") || !FilePath(temporary, sizeof(temporary), name, ".tmp"))
		return false;
	FILE *file = fopen(temporary, "wb");
	if (!file)
		return false;
	const bool whole = fwrite(data, 1, size, file) == size;
	return (!fclose(file) && whole && !rename(temporary, path)) || (unlink(temporary), false);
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
