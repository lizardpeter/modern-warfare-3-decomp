// The frame the render thread records, the window it is shown in, and the render targets (engine.h).

#include <string.h>

#include "engine.h"
#include "gfx_copy.h"
#include "vk_hdr.h"
#include "vk_latch.h"
#include "vk_platform.h"
#include "vk_present.h"

static GfxDevice s_device;
static VkCommandBuffer s_commands;  // null between a present and the next use
static volatile u32 s_thread;       // that started the frame

enum { COLOR_TARGETS = 4 };  // Direct3D 9's

// What Direct3D 9 keeps of the targets. A frame's GfxDevice starts with nothing set, while the engine sets only what changes.
static struct
{
	VkTexture *color[COLOR_TARGETS];
	VkTexture *depth;
	int viewport[4];
	float minZ, maxZ;
	int scissor[4];
	bool scissorTest;
} s_targets;

static struct
{
	VkRendererParms parms;
	bool running;
	VkTexture backBuffer;          // one reference is the renderer's own, so the engine's never free it
	char error[sizeof(gfxVk.error)];
	// The gamma ramp's high bytes, which are what a display of 8 bits a colour takes: red, green, blue, unused
	u8 ramp[256][4];
	bool rampChanges;              // it isn't the identity
	bool rampNew;                  // rampImage doesn't have it yet
	GfxVkImage rampImage;
} s_renderer;

// ---- the frame ---------------------------------------------------------------------------------------------
[[noreturn]] static void Lost()
{
	GfxVkPlatform_Fatal(gfxVk.error);
}

static void ApplyTargets()
{
	VkHdr_Target(s_targets.color[0]);
	GfxVkImage *color[COLOR_TARGETS];
	u32 count = 0;
	while (count < COLOR_TARGETS && s_targets.color[count] && s_targets.color[count]->image.image)
	{
		color[count] = &s_targets.color[count]->image;
		count++;
	}
	s_device.SetRenderTargets(count, color, s_targets.depth ? &s_targets.depth->image : nullptr);
}

static void ApplyViewport()
{
	// Vulkan has no viewport without an area; where Direct3D's has none nothing is drawn, which the scissor sees to
	const int rect[4] = {s_targets.viewport[0], s_targets.viewport[1], s_targets.viewport[2] > 0 ? s_targets.viewport[2] : 1,
		s_targets.viewport[3] > 0 ? s_targets.viewport[3] : 1};
	s_device.SetViewport(rect, s_targets.minZ, s_targets.maxZ);
}

// The rectangle a and b share, as x, y, width, height; false when they share none.
static bool Intersect(const int *a, const int *b, int *out)
{
	for (u32 i = 0; i < 2; i++)
	{
		const long long low = a[i] > b[i] ? a[i] : b[i];
		const long long endA = (long long)a[i] + a[i + 2], endB = (long long)b[i] + b[i + 2];
		const long long size = (endA < endB ? endA : endB) - low;
		out[i] = (int)low;
		out[i + 2] = size > 0 ? (int)size : 0;
	}
	return out[2] && out[3];
}

static void ApplyScissor()
{
	// Vulkan's scissor test can't be off: then it lets everything through. Its rectangle can't begin below zero either.
	static const int everything[4] = {0, 0, 0x7FFFFFFF, 0x7FFFFFFF};
	int rect[4];
	const bool any = Intersect(s_targets.scissorTest ? s_targets.scissor : everything, everything, rect);
	if (!any || s_targets.viewport[2] <= 0 || s_targets.viewport[3] <= 0)
		memset(rect, 0, sizeof(rect));
	s_device.SetScissor(rect);
}

GfxDevice *VkRecording()
{
	if (!s_commands)
	{
		if (!gfxVk.device)
		{
			GfxVk_SetError("the renderer isn't running", 0);
			return nullptr;
		}
		s_commands = GfxVk_BeginFrame();
		if (!s_commands)
			Lost();
		s_thread = GfxVkPlatform_ThreadId();
		s_device.Begin(s_commands);
		s_device.SetPixelCenters(true);
		s_device.SetCountsSamples(true);
		if (s_targets.color[0] || s_targets.depth)
		{
			ApplyTargets();
			ApplyViewport();
			ApplyScissor();
		}
	}
	if (VkResources_Waiting())
	{
		s_device.EndPass();
		VkResources_Flush(s_commands);
	}
	if (VkResources_Waiting())
	{
		s_device.EndPass();
		VkResources_Flush(s_commands);
	}
	return &s_device;
}

VkCommandBuffer VkCommands()
{
	GfxDevice *device = VkRecording();
	if (!device)
		return VK_NULL_HANDLE;
	device->EndPass();
	return s_commands;
}

void VkFrame_Flush()
{
	if (!s_commands)
		return;
	s_device.EndPass();
	VkLatch_Submitting(false);
	s_commands = GfxVk_Flush();
	if (!s_commands)
		Lost();
	VkLatch_Flushed(s_commands);
	s_device.Continue(s_commands);
}

bool VkFrame_Holds(u64 position)
{
	return s_thread == GfxVkPlatform_ThreadId() && s_commands && position >= GfxVk_Position();
}

void VkFrame_Submit()
{
	if (!s_commands)
		return;
	s_device.End();
	s_commands = VK_NULL_HANDLE;
	VkLatch_Submitting(true);
	if (!GfxVk_EndFrame())
		Lost();
}

// ---- the back buffer ---------------------------------------------------------------------------------------
u32 VkRenderer_SampleCount(u32 multiSampleType)
{
	// D3DMULTISAMPLE_NONMASKABLE, 1, has as many samples as the driver likes; the game never asks for it
	if (multiSampleType <= 1)
		return 1;
	// Vulkan's counts are powers of two, as every GPU's; the bit for n samples is n
	const VkPhysicalDeviceLimits *limits = &gfxVk.properties.limits;
	const VkSampleCountFlags all = limits->framebufferColorSampleCounts & limits->framebufferDepthSampleCounts
		& limits->framebufferStencilSampleCounts;
	return (multiSampleType & (multiSampleType - 1)) == 0 && all & multiSampleType ? multiSampleType : 0;
}

static bool MakeBackBuffer(const VkRendererParms *parms)
{
	VkTexture *texture = &s_renderer.backBuffer;
	const u32 samples = VkRenderer_SampleCount(parms->multiSampleType);
	if (!GfxVkD3d9_Format(parms->d3dFormat, &texture->format) || texture->format.depth || !samples || !parms->width
		|| !parms->height)
	{
		GfxVk_SetError("a back buffer the renderer can't make", 0);
		return false;
	}
	GfxVkImageParms image = {};
	image.format = texture->format.format;
	image.width = parms->width;
	image.height = parms->height;
	image.depth = image.mipLevels = image.arrayLayers = 1;
	image.samples = (VkSampleCountFlagBits)samples;
	image.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
		| VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	image.components = texture->format.components;
	image.srgbTargetFormat = texture->format.srgbFormat;
	if (!GfxVkImage_Create(&texture->image, &image))
		return false;
	texture->d3dFormat = parms->d3dFormat;
	texture->usage = 1;
	texture->references = 1;
	GfxDevice *device = VkRecording();
	const float black[4] = {0, 0, 0, 1};
	if (device)
		device->ClearColor(&texture->image, black);
	return device != nullptr;
}

VkTexture *VkRenderer_BackBuffer()
{
	__atomic_add_fetch(&s_renderer.backBuffer.references, 1, __ATOMIC_RELAXED);
	return &s_renderer.backBuffer;
}

// ---- starting and stopping ---------------------------------------------------------------------------------
static bool Failed(const char **error)
{
	memcpy(s_renderer.error, gfxVk.error, sizeof(s_renderer.error));
	*error = s_renderer.error;
	return false;
}

bool VkRenderer_Start(const VkRendererParms *parms, const char **error)
{
	if (s_renderer.running)
		VkRenderer_Stop();
	GfxVkInitParms init = {};
	init.window = parms->window;
	init.surfaceExtension = parms->surfaceExtension;
	init.width = parms->width;
	init.height = parms->height;
	init.validation = parms->validation;
	init.vsync = parms->vsync;
	s_renderer.running = true;
	if (!GfxVk_Init(&init) || !MakeBackBuffer(parms))
	{
		Failed(error);
		VkRenderer_Stop();
		return false;
	}
	s_renderer.parms = *parms;
	VkLatch_Start();
	return true;
}

bool VkRenderer_Reset(const VkRendererParms *parms, const char **error)
{
	if (parms->window != s_renderer.parms.window)
	{
		GfxVk_SetError("the renderer can't move to another window", 0);
		return Failed(error);
	}
	VkFrame_Submit();
	memset(&s_targets, 0, sizeof(s_targets));
	GfxVkImage_Destroy(&s_renderer.backBuffer.image);
	if (!MakeBackBuffer(parms) || (gfxVk.hasSwapChain && !GfxVk_ResizeSwapChain(parms->width, parms->height, parms->vsync)))
		return Failed(error);
	s_renderer.parms = *parms;
	return true;
}

bool VkRenderer_RemakeSwapChain()
{
	VkFrame_Submit();
	return !gfxVk.hasSwapChain || GfxVk_ResizeSwapChain(gfxVk.swap.width, gfxVk.swap.height, gfxVk.swap.vsync);
}

void VkRenderer_WaitIdle()
{
	VkFrame_Submit();
	if (gfxVk.device)
		GfxVk_WaitIdle();
}

void VkRenderer_Stop()
{
	if (!s_renderer.running)
		return;
	if (gfxVk.device)
	{
		if (s_commands)
		{
			// not VkFrame_Submit: a GPU that is lost here is no reason to stop stopping
			s_device.End();
			s_commands = VK_NULL_HANDLE;
			VkLatch_Submitting(true);
			GfxVk_EndFrame();
		}
		GfxVk_WaitIdle();
		VkLatch_Stop();
		GfxVkImage_Destroy(&s_renderer.backBuffer.image);
		GfxVkImage_Destroy(&s_renderer.rampImage);
		VkHdr_Stop();
		GfxVkCopy_Shutdown();
		GfxVkPipelines_Shutdown();
		GfxVkD3d9_Shutdown();
	}
	GfxVk_Shutdown();
	memset(&s_targets, 0, sizeof(s_targets));
	memset(&s_renderer.backBuffer, 0, sizeof(s_renderer.backBuffer));
	s_renderer.running = false;
	s_renderer.rampNew = true;  // the ramp set outlives the image it was in
}

IDirect3DDevice9 *VkRenderer_Device()
{
	return s_renderer.running ? (IDirect3DDevice9 *)&s_device : nullptr;
}

// ---- showing it --------------------------------------------------------------------------------------------
void VkRenderer_SetGammaRamp(const D3DGAMMARAMP *ramp)
{
	const unsigned short *const colors[3] = {ramp->red, ramp->green, ramp->blue};
	s_renderer.rampChanges = false;
	for (u32 i = 0; i < 256; i++)
	{
		for (u32 color = 0; color < 3; color++)
		{
			s_renderer.ramp[i][color] = (u8)(colors[color][i] >> 8);
			s_renderer.rampChanges |= s_renderer.ramp[i][color] != i;
		}
	}
	s_renderer.rampNew = true;
	VkHdr_SetGammaRamp(ramp, s_renderer.rampChanges);
}

bool VkRenderer_ShowsGammaRamp()
{
	return s_renderer.parms.fullscreen;
}

// The ramp's image with the ramp in it, or null.
static GfxVkImage *RampImage()
{
	GfxVkImage *image = &s_renderer.rampImage;
	if (!image->image)
	{
		GfxVkImageParms parms = {};
		parms.format = VK_FORMAT_R8G8B8A8_UNORM;
		parms.width = 256;
		parms.height = parms.depth = parms.mipLevels = parms.arrayLayers = 1;
		parms.samples = VK_SAMPLE_COUNT_1_BIT;
		parms.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		if (!GfxVkImage_Create(image, &parms))
			return nullptr;
		s_renderer.rampNew = true;
	}
	if (s_renderer.rampNew)
	{
		GfxVkUpload upload;
		if (!GfxVkUpload_Alloc(sizeof(s_renderer.ramp), 4, &upload))
			return nullptr;
		memcpy(upload.data, s_renderer.ramp, sizeof(s_renderer.ramp));
		GfxVkImage_Transition(s_commands, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
		VkBufferImageCopy region = {};
		region.bufferOffset = upload.offset;
		region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
		region.imageExtent = {256, 1, 1};
		vk.CmdCopyBufferToImage(s_commands, upload.buffer, image->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
		s_renderer.rampNew = false;
	}
	return image;
}

void VkFrame_Present()
{
	GfxDevice *device = VkRecording();
	if (!device)
		return;
	device->EndPass();
	GfxVkImage *image;
	if (!GfxVk_AcquireBackBuffer(&image))
		Lost();
	if (image && GfxVkPresent_Output() != GFXVK_OUTPUT_SDR)
	{
		if (!VkHdr_Show(&s_renderer.backBuffer.image, image))
			Lost();
	}
	else if (image)
	{
		GfxVkImage *from = &s_renderer.backBuffer.image;
		GfxVkCopy copy = {};
		copy.from = from;
		copy.fromRect.extent = {from->extent.width, from->extent.height};
		copy.to = image;
		copy.toRect.extent = {image->extent.width, image->extent.height};
		copy.linear = from->extent.width != image->extent.width || from->extent.height != image->extent.height;
		if (s_renderer.parms.fullscreen && s_renderer.rampChanges)
			copy.ramp = RampImage();
		if (!GfxVkCopy_Rect(device, s_commands, &copy, false))
		{
			GfxVk_SetError("the back buffer can't be brought to the window", 0);
			Lost();
		}
	}
	VkFrame_Submit();
	VkHdr_NextFrame();
}

// ---- render targets ----------------------------------------------------------------------------------------
void VkTargets_SetColor(u32 index, VkTexture *texture, u32 width, u32 height)
{
	if (index >= COLOR_TARGETS || !VkRecording())
		return;
	s_targets.color[index] = texture;
	ApplyTargets();
	if (index)
		return;
	VkTargets_SetScissor(0, 0, (int)width, (int)height);
	VkTargets_SetViewport(0, 0, (int)width, (int)height, 0.0f, 1.0f);
}

void VkTargets_SetDepthStencil(VkTexture *texture)
{
	if (!VkRecording())
		return;
	s_targets.depth = texture;
	ApplyTargets();
}

void VkTargets_SetViewport(int x, int y, int width, int height, float minZ, float maxZ)
{
	if (!VkRecording())
		return;
	const int rect[4] = {x, y, width, height};
	memcpy(s_targets.viewport, rect, sizeof(rect));
	s_targets.minZ = minZ;
	s_targets.maxZ = maxZ;
	ApplyViewport();
	ApplyScissor();
}

void VkTargets_SetScissor(int x, int y, int width, int height)
{
	if (!VkRecording())
		return;
	const int rect[4] = {x, y, width, height};
	memcpy(s_targets.scissor, rect, sizeof(rect));
	ApplyScissor();
}

void VkTargets_SetScissorTest(bool enable)
{
	if (!VkRecording())
		return;
	s_targets.scissorTest = enable;
	ApplyScissor();
}

void VkTargets_Forget(const VkTexture *texture)
{
	bool any = false;
	for (VkTexture *&color : s_targets.color)
	{
		any |= color == texture;
		if (color == texture)
			color = nullptr;
	}
	any |= s_targets.depth == texture;
	if (s_targets.depth == texture)
		s_targets.depth = nullptr;
	if (any && s_commands)
		ApplyTargets();
}

static float SrgbOf(float linear)
{
	return linear <= 0.0031308f ? linear * 12.92f : 1.055f * __builtin_powf(linear, 1.0f / 2.4f) - 0.055f;
}

bool VkTargets_Clear(u32 flags, const RECT *rects, u32 count, u32 color, float z, u32 stencil, bool srgbWrite)
{
	const VkImageAspectFlags depthAspects = s_targets.depth ? s_targets.depth->image.aspect : 0;
	if ((flags & 2 && !(depthAspects & VK_IMAGE_ASPECT_DEPTH_BIT)) || (flags & 4 && !(depthAspects & VK_IMAGE_ASPECT_STENCIL_BIT)))
		return false;
	GfxDevice *device = VkRecording();
	if (!device)
		return false;
	const VkImageAspectFlags aspects = (flags & 1 ? VK_IMAGE_ASPECT_COLOR_BIT : 0) | (flags & 2 ? VK_IMAGE_ASPECT_DEPTH_BIT : 0)
		| (flags & 4 ? VK_IMAGE_ASPECT_STENCIL_BIT : 0);
	float rgba[4];
	for (u32 i = 0; i < 4; i++)
		rgba[i] = (float)(color >> (i == 3 ? 24 : 16 - 8 * i) & 0xFF) / 255.0f;
	for (u32 i = 0; srgbWrite && i < 3; i++)
		rgba[i] = SrgbOf(rgba[i]);
	z = z < 0.0f ? 0.0f : z > 1.0f ? 1.0f : z;
	int limit[4];
	memcpy(limit, s_targets.viewport, sizeof(limit));
	if (s_targets.scissorTest && !Intersect(limit, s_targets.scissor, limit))
		return true;
	if (!rects)
		count = 1;
	bool cleared = true;
	for (u32 done = 0; done < count; )
	{
		VkRect2D clipped[32];
		u32 n = 0;
		for (; done < count && n < 32; done++)
		{
			int rect[4];
			memcpy(rect, limit, sizeof(rect));
			if (rects)
			{
				const int wanted[4] = {rects[done].left, rects[done].top, rects[done].right - rects[done].left,
					rects[done].bottom - rects[done].top};
				if (!Intersect(limit, wanted, rect))
					continue;
			}
			clipped[n++] = {{rect[0], rect[1]}, {(u32)(rect[2] > 0 ? rect[2] : 0), (u32)(rect[3] > 0 ? rect[3] : 0)}};
		}
		cleared &= device->ClearTargets(aspects, rgba, z, (u8)stencil, clipped, n);
	}
	return cleared;
}
