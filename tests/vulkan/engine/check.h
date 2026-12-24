// What the tests of the engine's side share (tests/vulkan/run.py): a failure count and a device to start and end with.
#pragma once

#include <stdio.h>

#include "engine.h"

static int s_failures;

#define CHECK(condition, ...) \
	do \
	{ \
		if (!(condition)) \
		{ \
			s_failures++; \
			printf("FAIL %s:%d: ", __FILE__, __LINE__); \
			printf(__VA_ARGS__); \
			printf("\n"); \
		} \
	} while (0)

// The late latch (vk_latch.cpp) as it is while nothing is latched, for the files that call it: test_latch.cpp has it itself.
#ifndef WITH_LATCH
#include "vk_latch.h"
VkLatchState vkLatch;
void VkLatch_Start() {}
void VkLatch_Stop() {}
void VkLatch_Submitting(bool) {}
void VkLatch_Flushed(VkCommandBuffer) {}
bool VkLatch_Patch(VkDeviceSize, u32, u32) { return true; }
#endif

inline bool StartVulkan()
{
	GfxVkInitParms parms = {};
	parms.validation = true;
	if (GfxVk_Init(&parms))
		return true;
	printf("FAIL init: %s\n", gfxVk.error);
	return false;
}

inline int Finish(const char *what)
{
	GfxVkD3d9_Shutdown();
	GfxVk_Shutdown();
	printf("%s: %d failure(s)\n", what, s_failures);
	return s_failures != 0;
}

// HDR (vk_hdr.h) for the tests that aren't about it: off.
__attribute__((weak)) void VkHdr_Target(VkTexture *) {}
__attribute__((weak)) bool VkHdr_Show(GfxVkImage *, GfxVkImage *) { return false; }
__attribute__((weak)) void VkHdr_NextFrame() {}
__attribute__((weak)) void VkHdr_SetGammaRamp(const D3DGAMMARAMP *, bool) {}
__attribute__((weak)) void VkHdr_Stop() {}
