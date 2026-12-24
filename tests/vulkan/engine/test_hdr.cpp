// sources: vk_frame.cpp vk_copies.cpp vk_hdr.cpp
// HDR (vk_hdr.cpp, gfx_wide.cpp, vk_present.cpp): that the picture in 8 bits is the same to the bit with HDR on; that what is shown
// is that picture, brighter than white where the scene was; and that the monitor gets it by the formulas of SMPTE ST 2084 and
// scRGB, worked out here in doubles. The swap chain is the test's own, so that it can have the HDR formats a software driver's
// surface doesn't, and be read back.
#include <math.h>
#include <stdarg.h>

#include <fstream>
#include <sstream>

#include "textures.h"
#include "gfx_wide.h"
#include "gfx_wide_shaders.h"
#include "qcommon/dvar.h"
#include "vk_hdr.h"
#include "vk_present.h"

// ---- the engine's ------------------------------------------------------------------------------------------
GfxRenderTarget gfxRenderTargets[16];
static dvar_t s_dvars[4];
static dvar_t *const s_hdr = &s_dvars[0], *const s_paperWhite = &s_dvars[1], *const s_interfaceWhite = &s_dvars[2],
	*const s_peak = &s_dvars[3];
const dvar_t *Dvar_RegisterBool(const char *name, bool value, unsigned int flags, const char *)
{
	CHECK(!strcmp(name, "r_hdr") && !value && flags == 1, "%s", name);
	s_hdr->current.enabled = value;
	return s_hdr;
}
const dvar_t *Dvar_RegisterFloat(const char *name, float value, float, float, unsigned int flags, const char *)
{
	dvar_t *dvar = !strcmp(name, "r_hdrPaperWhite") ? s_paperWhite : !strcmp(name, "r_hdrPeak") ? s_peak : s_interfaceWhite;
	CHECK(flags == 1, "%s isn't kept", name);
	dvar->current.value = value;
	return dvar;
}
static VkHdrMonitor s_monitor;
VkHdrMonitor VkHdrMonitor_Get() { return s_monitor; }

// ---- a window that can show HDR ----------------------------------------------------------------------------
static VkSurfaceFormatKHR s_formats[3] = {{VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR}};
static u32 s_formatCount = 1;
static GfxVkImage s_images[3];
static u32 s_next, s_chains, s_metadataCalls;
static VkSwapchainCreateInfoKHR s_chain;
static VkHdrMetadataEXT s_metadata;
static std::vector<u8> s_shown;    // the last image presented

static VkResult VKAPI_PTR Formats(VkPhysicalDevice, VkSurfaceKHR, uint32_t *count, VkSurfaceFormatKHR *out)
{
	memcpy(out, s_formats, s_formatCount * sizeof(*out));
	*count = s_formatCount;
	return VK_SUCCESS;
}
static VkResult VKAPI_PTR CreateChain(VkDevice, const VkSwapchainCreateInfoKHR *info, const VkAllocationCallbacks *, VkSwapchainKHR *out)
{
	s_chain = *info;
	for (GfxVkImage &image : s_images)
	{
		GfxVkImage_Destroy(&image);
		GfxVkImageParms parms = {};
		parms.format = info->imageFormat;
		parms.width = info->imageExtent.width;
		parms.height = info->imageExtent.height;
		parms.depth = parms.mipLevels = parms.arrayLayers = 1;
		parms.samples = VK_SAMPLE_COUNT_1_BIT;
		parms.usage = info->imageUsage | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
		CHECK(GfxVkImage_Create(&image, &parms), "%s", gfxVk.error);
	}
	*out = (VkSwapchainKHR)(size_t)++s_chains;
	return VK_SUCCESS;
}
static void VKAPI_PTR DestroyChain(VkDevice, VkSwapchainKHR, const VkAllocationCallbacks *) {}
static VkResult VKAPI_PTR Images(VkDevice, VkSwapchainKHR, uint32_t *count, VkImage *out)
{
	*count = 3;
	for (u32 i = 0; out && i < 3; i++)
		out[i] = s_images[i].image;
	return VK_SUCCESS;
}
static void Signal(VkSemaphore wait, VkSemaphore signal)
{
	VkSemaphoreSubmitInfo in = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO}, out = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
	in.semaphore = wait;
	out.semaphore = signal;
	in.stageMask = out.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	VkSubmitInfo2 submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
	submit.waitSemaphoreInfoCount = wait ? 1 : 0;
	submit.pWaitSemaphoreInfos = &in;
	submit.signalSemaphoreInfoCount = signal ? 1 : 0;
	submit.pSignalSemaphoreInfos = &out;
	vk.QueueSubmit2(gfxVk.queue, 1, &submit, VK_NULL_HANDLE);
}
static VkResult VKAPI_PTR Acquire(VkDevice, VkSwapchainKHR, uint64_t, VkSemaphore semaphore, VkFence, uint32_t *index)
{
	*index = s_next++ % 3;
	Signal(VK_NULL_HANDLE, semaphore);
	return VK_SUCCESS;
}
// The bytes of an image that was given to the queue in `layout`.
static std::vector<u8> Bytes(GfxVkImage image, VkImageLayout layout, u32 texel)
{
	GfxVkBuffer buffer;
	const u32 size = image.extent.width * image.extent.height * texel;
	CHECK(GfxVkBuffer_Create(&buffer, size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true), "%s", gfxVk.error);
	VkCommandPoolCreateInfo poolInfo = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
	poolInfo.queueFamilyIndex = gfxVk.queueFamily;
	VkCommandPool pool;
	vk.CreateCommandPool(gfxVk.device, &poolInfo, nullptr, &pool);
	VkCommandBufferAllocateInfo alloc = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
	alloc.commandPool = pool;
	alloc.commandBufferCount = 1;
	VkCommandBuffer cmd;
	vk.AllocateCommandBuffers(gfxVk.device, &alloc, &cmd);
	VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
	vk.BeginCommandBuffer(cmd, &begin);
	image.layout = layout;
	GfxVkImage_Transition(cmd, &image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
	VkBufferImageCopy region = {};
	region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
	region.imageExtent = image.extent;
	vk.CmdCopyImageToBuffer(cmd, image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer.buffer, 1, &region);
	GfxVkImage_Transition(cmd, &image, layout);
	vk.EndCommandBuffer(cmd);
	VkCommandBufferSubmitInfo cmdInfo = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
	cmdInfo.commandBuffer = cmd;
	VkSubmitInfo2 submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
	submit.commandBufferInfoCount = 1;
	submit.pCommandBufferInfos = &cmdInfo;
	vk.QueueSubmit2(gfxVk.queue, 1, &submit, VK_NULL_HANDLE);
	vk.DeviceWaitIdle(gfxVk.device);
	const u8 *mapped = (const u8 *)buffer.allocation.mapped;
	std::vector<u8> bytes(mapped, mapped + size);
	vk.DestroyCommandPool(gfxVk.device, pool, nullptr);
	GfxVkBuffer_Destroy(&buffer);
	return bytes;
}
static VkResult VKAPI_PTR Present(VkQueue, const VkPresentInfoKHR *info)
{
	Signal(info->pWaitSemaphores[0], VK_NULL_HANDLE);
	const GfxVkImage &image = s_images[info->pImageIndices[0]];
	s_shown = Bytes(image, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, image.format == VK_FORMAT_R16G16B16A16_SFLOAT ? 8 : 4);
	return VK_SUCCESS;
}
static void VKAPI_PTR SetMetadata(VkDevice, uint32_t, const VkSwapchainKHR *, const VkHdrMetadataEXT *metadata)
{
	s_metadata = *metadata;
	s_metadataCalls++;
}

static PFN_vkGetInstanceProcAddr s_getInstance;
static PFN_vkGetDeviceProcAddr s_getDevice;
static PFN_vkVoidFunction VKAPI_PTR DeviceFunction(VkDevice device, const char *what)
{
	static const struct { const char *name; PFN_vkVoidFunction ours; } own[] = {
		{"vkCreateSwapchainKHR", (PFN_vkVoidFunction)CreateChain}, {"vkDestroySwapchainKHR", (PFN_vkVoidFunction)DestroyChain},
		{"vkGetSwapchainImagesKHR", (PFN_vkVoidFunction)Images}, {"vkAcquireNextImageKHR", (PFN_vkVoidFunction)Acquire},
		{"vkQueuePresentKHR", (PFN_vkVoidFunction)Present}, {"vkSetHdrMetadataEXT", (PFN_vkVoidFunction)SetMetadata}};
	for (const auto &function : own)
		if (!strcmp(what, function.name))
			return function.ours;
	return s_getDevice(device, what);
}
static PFN_vkVoidFunction VKAPI_PTR InstanceFunction(VkInstance instance, const char *what)
{
	if (!strcmp(what, "vkGetPhysicalDeviceSurfaceFormatsKHR"))
		return (PFN_vkVoidFunction)Formats;
	const PFN_vkVoidFunction found = s_getInstance(instance, what);
	if (strcmp(what, "vkGetDeviceProcAddr"))
		return found;
	s_getDevice = (PFN_vkGetDeviceProcAddr)found;
	return (PFN_vkVoidFunction)DeviceFunction;
}
extern PFN_vkGetInstanceProcAddr (*hostStandIn)(PFN_vkGetInstanceProcAddr real);
static PFN_vkGetInstanceProcAddr Loader(PFN_vkGetInstanceProcAddr real)
{
	s_getInstance = real;
	return InstanceFunction;
}

// ---- the formulas ------------------------------------------------------------------------------------------
static double Decode(double v) { return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4); }
static double Encode(double v) { return v <= 0.0031308 ? v * 12.92 : 1.055 * pow(v, 1 / 2.4) - 0.055; }
static double Pq(double nits)
{
	const double y = pow(nits / 10000, 2610.0 / 16384);
	return pow((3424.0 / 4096 + 2413.0 / 128 * y) / (1 + 2392.0 / 128 * y), 2523.0 / 32);
}
static double Half(u16 h)
{
	const int e = h >> 10 & 31, m = h & 1023;
	const double v = e == 31 ? 1e30 : e ? ldexp(1024 + m, e - 25) : ldexp(m, -24);
	return h >> 15 ? -v : v;
}
struct Look  // what the settings make of 1
{
	double white, start, peak;
	bool ramp;
};
static double Ramp(double v)  // the gamma ramp of TestRamp, between its entries
{
	const double clamped = v < 1 ? v : 1, at = clamped * 255;
	const int i = at < 254 ? (int)at : 254;
	const auto entry = [](int n) { return floor(pow(n / 255.0, 1 / 0.8) * 65535 + 0.5) / 65535; };
	return entry(i) + (entry(i + 1) - entry(i)) * (at - i) + (v - clamped);
}
static void Nits(const double *encoded, const Look &look, double *nits)
{
	double brightest = 0;
	for (int i = 0; i < 3; i++)
	{
		nits[i] = Decode(look.ramp ? Ramp(encoded[i]) : encoded[i]) * look.white;
		brightest = nits[i] > brightest ? nits[i] : brightest;
	}
	if (brightest <= look.start)
		return;
	const double range = look.peak - look.start, bent = look.start + range * (1 - exp(-(brightest - look.start) / range));
	for (int i = 0; i < 3; i++)
		nits[i] *= bent / brightest;
}

// ---- drawing -----------------------------------------------------------------------------------------------
enum { W = 64, H = 48 };
static VkTexture *s_back, *s_resolved, *s_work;
static GfxVkShader *s_film, *s_read;

enum Mix { REPLACE, OVER, ADD, MULTIPLY };
static const u32 s_mixBits[] = {0, 0x165, 0x122, 0x119};  // D3DBLENDOP_ADD; SRCALPHA INVSRCALPHA, ONE ONE, DESTCOLOR ZERO

// Two triangles over a rectangle, their colour going from `left` to `right`; by `shader`, or as it is.
static void Fill(float x0, float y0, float x1, float y1, const float *left, const float *right, Mix mix, bool srgb,
	VkTexture *target, GfxVkShader *shader = nullptr, VkTexture *reads = nullptr, bool decoded = false)
{
	const float w = (float)target->image.extent.width, h = (float)target->image.extent.height;
	const float l = (x0 - 0.5f) / w * 2 - 1, r = (x1 - 0.5f) / w * 2 - 1, t = 1 - (y0 - 0.5f) / h * 2, b = 1 - (y1 - 0.5f) / h * 2;
	Vertex v[6] = {{l, t, 0, 1}, {r, t, 0, 1}, {l, b, 0, 1}, {r, t, 0, 1}, {r, b, 0, 1}, {l, b, 0, 1}};
	for (int i = 0; i < 6; i++)
	{
		const float *color = v[i].x == l ? left : right;
		const float uv[4] = {v[i].x == l ? x0 / w : x1 / w, v[i].y == t ? y0 / h : y1 / h, 0, 0};
		memcpy(&v[i].r, reads ? uv : color, 16);
	}
	VkTargets_SetColor(0, target, target->image.extent.width, target->image.extent.height);
	GfxDevice *device = VkRecording();
	GfxVkD3d9RenderState wanted = {};
	wanted.stateBits[0] = 0x18000800 | s_mixBits[mix] | (mix ? s_mixBits[mix] << 16 & 0x7FF0000 : 0) | (srgb ? 0x40000000 : 0);
	wanted.stateBits[1] = 2;
	wanted.targetAlphaMax = 255;
	const bool through = GfxVkD3d9_SrgbThroughTarget(wanted.stateBits[0]) && target->image.srgbTargetView;
	wanted.srgbInShader = !through;
	const GfxVkD3d9States *states = GfxVkD3d9_States(&wanted);
	GfxVkUpload upload;
	CHECK(GfxVkUpload_Alloc(sizeof(v), 16, &upload), "%s", gfxVk.error);
	memcpy(upload.data, v, sizeof(v));
	device->SetSrgbWrite(through);
	device->SetRenderStates(states->blend, states->depthStencil, states->rasterizer, 0);
	device->SetPixelVariant(&states->pixelVariant);
	device->SetVertexLayout(s_layout);
	device->SetVertexBuffer(0, upload.buffer, upload.offset, sizeof(Vertex));
	device->SetTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
	device->SetShader(GFXVK_VS, s_vs);
	device->SetShader(GFXVK_PS, shader ? shader : s_ps);
	device->SetTexture(GFXVK_PS, 0, reads ? &reads->image : nullptr,
		reads ? decoded ? reads->image.srgbTextureView : reads->image.textureView : VK_NULL_HANDLE);
	device->SetSampler(GFXVK_PS, 0, gfxVk.nullSampler);
	CHECK(device->Draw(6, 1, 0, 0), "draw: %s", gfxVk.error);
	device->SetSrgbWrite(false);
}
static void Fill(float x0, float y0, float x1, float y1, float r, float g, float b, float a, Mix mix, bool srgb, VkTexture *target)
{
	const float color[4] = {r, g, b, a};
	Fill(x0, y0, x1, y1, color, color, mix, srgb, target);
}

// A target as the engine's R_InitRenderTargets makes them.
static VkTexture *Target(int index, u32 samples)
{
	VkTexture *texture = Texture(W, H, 0x15, 1, samples);
	if (samples == 1)
	{
		// one that is read, decoded or not (Image_SetupRenderTarget's), which the tests' plain textures aren't
		GfxVkImage_Destroy(&texture->image);
		GfxVkImageParms image = {};
		image.format = VK_FORMAT_B8G8R8A8_UNORM;
		image.srgbTextureFormat = image.srgbTargetFormat = VK_FORMAT_B8G8R8A8_SRGB;
		image.width = W;
		image.height = H;
		image.depth = image.mipLevels = image.arrayLayers = 1;
		image.samples = VK_SAMPLE_COUNT_1_BIT;
		image.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT
			| VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
		CHECK(GfxVkImage_Create(&texture->image, &image), "%s", gfxVk.error);
	}
	gfxRenderTargets[index].color = (IDirect3DSurface9 *)texture;
	return texture;
}

// Everything the engine does to a picture: the scene's kinds of blending, colours brighter than white, a copy that is read, a
// blur without the curve, grading, and the interface. `post`: with the post effects.
static void Scene(bool post)
{
	const float dark[4] = {0, 0.02f, 0.1f, 1}, bright[4] = {4, 2, 1, 1};
	VkTargets_SetColor(0, s_back, W, H);
	VkTargets_Clear(1, nullptr, 0, 0xFF305070, 0, 0, false);
	Fill(0, 0, W, 24, dark, bright, REPLACE, true, s_back);          // the world: linear, encoded as it is written
	Fill(8, 4, 56, 10, 1.0f, 0.5f, 0.2f, 0.4f, OVER, true, s_back);   // decals: over it decoded
	Fill(0, 12, 40, 20, 0.5f, 0.5f, 0.5f, 1, ADD, false, s_back);     // effects: as stored
	Fill(16, 14, 48, 30, 0.7f, 0.6f, 0.9f, 0.5f, ADD, false, s_back);
	Fill(24, 0, 60, 40, 0.2f, 0.2f, 0.2f, 0.5f, OVER, false, s_back);  // smoke over what was cut at white
	Fill(30, 2, 34, 46, 0.5f, 0.8f, 1.0f, 1, MULTIPLY, false, s_back);
	Fill(4, 32, 12, 44, NAN, -1.0f, INFINITY, 1, REPLACE, false, s_back);
	if (post)
	{
		CHECK(VkTexture_StretchRect(s_back, nullptr, s_resolved, nullptr, 2), "resolve");
		Fill(0, 0, W, H, nullptr, nullptr, REPLACE, true, s_work, s_read, s_resolved, true);
		Fill(0, 0, W, H, nullptr, nullptr, REPLACE, false, s_back, s_film, s_resolved);
		Fill(0, 0, W, H, nullptr, nullptr, ADD, false, s_back, s_read, s_work);
	}
	VkHdr_EndScene(true);
	Fill(0, 40, 4, H, 1, 1, 1, 1, REPLACE, false, s_back);            // the interface
	Fill(42, 0, W, 8, 1, 1, 1, 0.5f, OVER, false, s_back);
}

// The back buffer's 8 bits, resolved.
static std::vector<u32> Picture()
{
	VkTexture *copy = Texture(W, H, 0x15, 1);
	CHECK(VkTexture_StretchRect(s_back, nullptr, copy, nullptr, 0), "resolve");
	std::vector<u32> pixels = Pixels(copy);
	VkTexture_Release(copy);
	return pixels;
}
// Its second image, resolved: r, g, b of each pixel.
static std::vector<double> Wide(VkTexture *of = nullptr)
{
	GfxVkImageParms parms = {};
	parms.format = VK_FORMAT_R16G16B16A16_SFLOAT;
	parms.width = W;
	parms.height = H;
	parms.depth = parms.mipLevels = parms.arrayLayers = 1;
	parms.samples = VK_SAMPLE_COUNT_1_BIT;
	parms.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	GfxVkImage copy;
	CHECK(GfxVkImage_Create(&copy, &parms), "%s", gfxVk.error);
	const VkRect2D all = {{0, 0}, {W, H}};
	VkCommands();
	CHECK(VkRecording()->CopyRect(&(of ? of : s_back)->image.wide->color, &all, &copy, &all, VK_FILTER_NEAREST), "resolve the second");
	VkFrame_Flush();
	const std::vector<u8> bytes = Bytes(copy, copy.layout, 8);
	GfxVkImage_Destroy(&copy);
	const u16 *texels = (const u16 *)bytes.data();
	std::vector<double> out;
	for (u32 i = 0; i < W * H * 4; i++)
		if (i % 4 != 3)
			out.push_back(Half(texels[i]));
	return out;
}

static VkRendererParms s_parms;
static void Restart(u32 samples)
{
	const char *error = "";
	s_parms.multiSampleType = samples;
	CHECK(VkRenderer_Reset(&s_parms, &error), "reset: %s", error);
	for (int i : {4, 6})
		if (gfxRenderTargets[i].color)
			VkTexture_Release(VkTextureOf(gfxRenderTargets[i].color));
	s_back = VkRenderer_BackBuffer();
	gfxRenderTargets[1].color = (IDirect3DSurface9 *)s_back;
	s_resolved = Target(4, 1);
	s_work = Target(6, 1);
}
static void Switch(bool on)
{
	s_hdr->current.enabled = on;
	for (int i = 0; i < 3; i++)
	{
		VkTargets_SetColor(0, s_back, W, H);
		VkFrame_Present();
	}
	CHECK(gfxVk.wideTargets == on, "HDR %d", gfxVk.wideTargets);
}

// What the swap chain got, against the formulas on the second image. Returns the largest difference, in steps of the format.
static void CheckShown(const Look &look, const char *what)
{
	const std::vector<double> wide = Wide();
	const bool pq = s_chain.imageColorSpace == VK_COLOR_SPACE_HDR10_ST2084_EXT;
	VkFrame_Present();
	double worst = 0;
	u32 at = 0, bright = 0;
	for (u32 i = 0; i < W * H; i++)
	{
		double nits[3];
		Nits(&wide[i * 3], look, nits);
		bright += nits[0] > look.start || nits[1] > look.start || nits[2] > look.start;
		double off = 0;
		if (pq)
		{
			static const double to2020[3][3] = {{0.627403896, 0.329283038, 0.043313066}, {0.069097289, 0.919540395, 0.011362316},
				{0.016391439, 0.088013308, 0.895595253}};
			u32 texel;
			memcpy(&texel, &s_shown[i * 4], 4);
			for (int c = 0; c < 3; c++)
			{
				const double value = to2020[c][0] * nits[0] + to2020[c][1] * nits[1] + to2020[c][2] * nits[2];
				off = fmax(off, fabs((texel >> 10 * c & 1023) - Pq(value) * 1023));
			}
			CHECK(texel >> 30 == 3, "alpha");
		}
		else
		{
			for (int c = 0; c < 3; c++)
			{
				u16 half;
				memcpy(&half, &s_shown[i * 8 + c * 2], 2);
				off = fmax(off, fabs(Half(half) - nits[c] / 80) / (nits[c] / 80 + 0.001) * 256);  // steps of a 256th
			}
		}
		if (off > worst)
			worst = off, at = i;
	}
	CHECK(worst < 0.75, "%s: pixel %u, %u is off by %.2f", what, at % W, at / W, worst);  // half a step is rounding
	printf("%s: at most %.2f steps from the formula, %u pixels brighter than white\n", what, worst, bright);
}

static const Look s_look = {200, 200, 1000, false};

// Those of the passes on second images (gfx_wide.cpp): made as HDR goes on, none in a scene.
static u32 OwnPipelines()
{
	static u32 s_count;
	s_count = 0;
	GfxVkPipelines_Visit([](const GfxVkPipeline *pipeline, void *) {
		s_count += !pipeline->key.wideDraw && pipeline->key.colorFormats[0] == GFXVK_WIDE_FORMAT;
	}, nullptr);
	return s_count;
}

static void TestPicture(u32 samples)
{
	std::vector<u32> plain[2];
	Restart(samples);
	Switch(false);
	for (int post = 0; post < 2; post++)
	{
		Scene(post);
		plain[post] = Picture();
	}
	CHECK(!s_back->image.wide, "a second image without HDR");
	Switch(true);
	CHECK(s_back->image.wide && s_resolved->image.wide && s_work->image.wide, "second images left to be made in a scene");
	const u32 own = OwnPipelines();
	for (int post = 0; post < 2; post++)
	{
		Scene(post);
		CHECK(own && OwnPipelines() == own, "%u samples: %u of the renderer's own pipelines left for a scene", samples, OwnPipelines() - own);
		const std::vector<u32> picture = Picture();
		CHECK(picture == plain[post], "%u samples, post %d: the 8 bits aren't what they are without HDR", samples, post);
		const std::vector<double> wide = Wide();
		// where the 8 bits aren't white, the second image is within half a step of them (and rounding); a post effect may
		// have made more of what was brighter than white before it, so there only what never was is held to it
		double worst = 0;
		u32 brighter = 0;
		for (u32 i = 0; i < W * H; i++)
		{
			for (u32 c = 0; c < 3; c++)
			{
				const int byte = picture[i] >> (16 - 8 * c) & 255;
				const double value = wide[i * 3 + c];
				brighter += value > 1.02;
				CHECK(value >= 0 && value < 200, "%f at %u", value, i);
				// (with several samples a pixel that an edge of the interface shares with one of the scene is averaged
				// otherwise: here the first row and column, where every rectangle begins)
				if (byte < 255 && (!post || i / W >= 32) && (samples == 1 || (i % W && i / W)))
					worst = fmax(worst, fabs(value * 255 - byte));
				if (byte == 255)
					CHECK(value > (post ? 0.99 : 0.997), "white is %f at %u, %u", value, i % W, i / W);
			}
		}
		// each of the interface's draws rounds its 8 bits again, and samples are averaged of rounded values
		CHECK(worst < (post ? 2.1 : 1.1), "%u samples, post %d: %f steps from the 8 bits", samples, post, worst);
		CHECK(brighter > 200, "%u samples, post %d: only %u values brighter than white", samples, post, brighter);
		CHECK(fabs(wide[(42 * W + 1) * 3] - 1) < 1e-3, "the interface's white is %f", wide[(42 * W + 1) * 3]);
		char what[64];
		snprintf(what, sizeof(what), "%u sample(s), post effects %d", samples, post);
		CheckShown(s_look, what);
	}
	Switch(false);
	CHECK(!s_back->image.wide && !s_resolved->image.wide && s_chain.imageColorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, "off again");
	Scene(true);
	const std::vector<u32> picture = Picture();
	CHECK(picture == plain[1], "off again: another picture");
	VkFrame_Present();
	if (samples == 1)
		CHECK(!memcmp(picture.data(), s_shown.data(), W * H * 4), "off again: shown otherwise");
}

// One colour of the scene through everything, against what it should come to.
static void TestValues()
{
	Restart(1);
	Switch(true);
	const auto shown = [](float value, bool post) {
		VkFrame_Present();  // the one before
		VkTargets_SetColor(0, s_back, W, H);
		VkTargets_Clear(1, nullptr, 0, 0xFF000000, 0, 0, false);
		Fill(0, 0, W, H, value, value, value, 1, REPLACE, true, s_back);
		if (post)
		{
			VkTexture_StretchRect(s_back, nullptr, s_resolved, nullptr, 2);
			Fill(0, 0, W, H, nullptr, nullptr, REPLACE, false, s_back, s_film, s_resolved);
		}
		VkHdr_EndScene(true);
		return Wide()[0];
	};
	for (float value : {0.001f, 0.18f, 0.5f, 0.999f, 1.0f, 1.5f, 3.0f, 10.0f})
		CHECK(fabs(shown(value, false) / Encode(value) - 1) < 2e-3, "%f became %f, not %f", value, shown(value, false), Encode(value));
	// graded: white comes to 0.9 there, and what is brighter than white keeps its distance from it
	for (float value : {0.5f, 1.0f, 3.0f})
		CHECK(fabs(shown(value, true) / (Encode(value) * 0.9) - 1) < 2e-3, "graded, %f became %f", value, shown(value, true));
	// out of proportion: finite
	CHECK(shown(1e30f, true) < 10, "%f", shown(1e30f, true));

	// a copy that the post effects read is settled: smoke over what 8 bits cut at white is what it is in 8 bits
	VkFrame_Present();
	VkTargets_SetColor(0, s_back, W, H);
	VkTargets_Clear(1, nullptr, 0, 0xFF000000, 0, 0, false);
	Fill(0, 0, W, H, 4, 4, 4, 1, REPLACE, true, s_back);
	Fill(0, 0, W, H, 0.2f, 0.2f, 0.2f, 0.5f, OVER, false, s_back);
	VkTexture_StretchRect(s_back, nullptr, s_resolved, nullptr, 2);
	CHECK(fabs(Wide(s_resolved)[0] * 255 - (Pixels(s_resolved)[0] & 255)) < 0.51, "smoke over white is %f in the copy, not %f",
		Wide(s_resolved)[0], (Pixels(s_resolved)[0] & 255) / 255.0);

	// the whites the player sets: the interface at its own, the scene's white at the scene's
	s_paperWhite->current.value = 160;
	s_interfaceWhite->current.value = 320;
	const double white = shown(1.0f, false);
	CHECK(fabs(Decode(white) * 320 - 160) < 0.7, "the scene's white is %f nits", Decode(white) * 320);
	Scene(true);
	const Look apart = {320, 320, 1000, false};
	CheckShown(apart, "the interface at 320, the scene at 160");
	s_peak->current.value = 450;
	Scene(true);
	const Look dim = {320, 320, 450, false};
	CheckShown(dim, "a peak of 450");
	CHECK(s_metadata.maxLuminance == 450 && s_metadata.maxContentLightLevel == 450, "the metadata's peak is %f", s_metadata.maxLuminance);
	s_peak->current.value = 0;
	s_paperWhite->current.value = s_interfaceWhite->current.value = 200;
	Scene(true);
	VkFrame_Present();
	CHECK(s_metadata.maxLuminance == 1000 && s_metadata.maxFrameAverageLightLevel == 400
		&& fabs(s_metadata.minLuminance - 0.05) < 1e-6, "the monitor's own range isn't back");

	// draws that read a target are made twice, and count once
	GfxVkOcclusion query = {};
	VkRecording()->OpenOcclusion(&query);
	Fill(0, 0, 10, 10, nullptr, nullptr, REPLACE, false, s_back, s_read, s_resolved);
	Fill(0, 0, 10, 10, 1, 1, 1, 1, REPLACE, false, s_back);
	VkRecording()->CloseOcclusion(&query);
	const u64 position = GfxVk_Position();
	VkFrame_Flush();
	GfxVk_WaitFor(position);
	CHECK(GfxVkOcclusion_Samples(&query) == 200, "%llu samples", GfxVkOcclusion_Samples(&query));
	GfxVkOcclusion_Destroy(&query);
}

static void TestRamp()
{
	D3DGAMMARAMP ramp;
	for (int i = 0; i < 256; i++)
		ramp.red[i] = ramp.green[i] = ramp.blue[i] = (unsigned short)floor(pow(i / 255.0, 1 / 0.8) * 65535 + 0.5);
	VkRenderer_SetGammaRamp(&ramp);
	Scene(true);
	const Look ramped = {200, 200, 1000, true};
	CheckShown(ramped, "with a gamma ramp");
	for (int i = 0; i < 256; i++)
		ramp.red[i] = ramp.green[i] = ramp.blue[i] = (unsigned short)(i * 257);
	VkRenderer_SetGammaRamp(&ramp);
	Scene(true);
	CheckShown(s_look, "without one again");
}

// The next best where something is missing, and the picture as it is without HDR.
static void TestWithout()
{
	Restart(1);
	s_hdr->current.enabled = true;
	const auto frames = [] {
		for (int i = 0; i < 3; i++)
		{
			VkTargets_SetColor(0, s_back, W, H);
			VkFrame_Present();
		}
	};
	s_monitor.hdr = false;
	frames();
	CHECK(!gfxVk.wideTargets && s_chain.imageColorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, "a monitor without HDR");
	s_monitor.hdr = true;
	frames();
	CHECK(gfxVk.wideTargets, "HDR switched on in Windows");
	s_monitor.hdr = false;
	frames();
	CHECK(!gfxVk.wideTargets && s_chain.imageColorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, "HDR switched off in Windows");
	s_monitor.hdr = true;
	const VkSurfaceFormatKHR kept = s_formats[1], keptOther = s_formats[2];
	s_formats[1] = {VK_FORMAT_R16G16B16A16_SFLOAT, VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT};
	s_formatCount = 2;
	frames();
	CHECK(gfxVk.wideTargets && s_chain.imageFormat == VK_FORMAT_R16G16B16A16_SFLOAT, "scRGB alone");
	Scene(true);
	CheckShown(s_look, "scRGB");
	Switch(false);
	s_formatCount = 1;
	s_hdr->current.enabled = true;
	frames();
	CHECK(!gfxVk.wideTargets && s_chain.imageFormat == VK_FORMAT_B8G8R8A8_UNORM, "a surface without HDR");
	s_formats[1] = kept;
	s_formats[2] = keptOther;
	s_formatCount = 3;
}

// gfx_wide_shaders.h is what wide/*.ps assemble to.
static void TestShaders(const char *folder)
{
	const struct { const char *name; const u32 *tokens; size_t count; } all[] = {{"settle", s_settle, sizeof(s_settle) / 4},
		{"linear", s_linear, sizeof(s_linear) / 4}, {"show_pq", s_show_pq, sizeof(s_show_pq) / 4},
		{"show_scrgb", s_show_scrgb, sizeof(s_show_scrgb) / 4}};
	for (const auto &shader : all)
	{
		std::ifstream file(std::string(folder) + "/" + shader.name + ".ps");
		std::stringstream text;
		text << file.rdbuf();
		std::string error;
		const std::vector<u32> tokens = Sm3_Assemble(text.str(), &error);
		CHECK(tokens.size() == shader.count && !memcmp(tokens.data(), shader.tokens, shader.count * 4), "%s.ps: %s", shader.name,
			error.c_str());
	}
}

int main()
{
	std::string source = __FILE__;
	source.resize(source.rfind("tests/vulkan"));
	TestShaders((source + "enhanced/gfx_vk/wide").c_str());

	hostStandIn = Loader;
	s_formats[1] = {VK_FORMAT_R16G16B16A16_SFLOAT, VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT};
	s_formats[2] = {VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_COLOR_SPACE_HDR10_ST2084_EXT};
	s_formatCount = 3;
	s_monitor = {true, 1000, 0.05f, 400};
	VkHdr_RegisterDvars();
	s_parms.width = W;
	s_parms.height = H;
	s_parms.d3dFormat = 0x15;
	s_parms.fullscreen = true;
	s_parms.validation = true;
	s_parms.surfaceExtension = "VK_EXT_headless_surface";
	const char *error = "";
	if (!VkRenderer_Start(&s_parms, &error))
	{
		printf("FAIL start: %s\n", error);
		return 1;
	}
	MakeDrawing();
	s_read = Shader("ps_3_0\ndcl_texcoord0 v0\ndcl_2d s0\ntexld r0, v0, s0\nmov oC0, r0\n");
	s_film = Shader("ps_3_0\ndef c0, 0.9, 1, 0, 0\ndcl_texcoord0 v0\ndcl_2d s0\ntexld r0, v0, s0\nmul oC0.xyz, r0, c0.x\nmov oC0.w, c0.y\n");
	for (u32 samples : {1, 4})
		if (VkRenderer_SampleCount(samples))
			TestPicture(samples);
	TestValues();
	TestRamp();
	TestWithout();
	CHECK(s_metadataCalls > 0, "no metadata");
	VkRenderer_WaitIdle();
	for (int i : {4, 6})
		VkTexture_Release(VkTextureOf(gfxRenderTargets[i].color));
	for (GfxVkImage &image : s_images)
		GfxVkImage_Destroy(&image);
	FreeDrawing();
	GfxVkShader_Destroy(s_read);
	GfxVkShader_Destroy(s_film);
	VkRenderer_Stop();
	printf("hdr: %d failure(s)\n", s_failures);
	return s_failures != 0;
}
