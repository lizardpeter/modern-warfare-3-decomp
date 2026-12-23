// sources: vk_frame.cpp vk_copies.cpp
// The renderer on a window (engine.h): what the window shows of the back buffer, read out of the swap chain's own images as
// they are presented. The swap chain is a real one on a headless surface; the surface's size and the presentation engine's
// answers are the test's, through the table of Vulkan's functions.
#include <math.h>

#include "textures.h"

static VkExtent2D s_window = {64, 48};     // the window's area
static VkResult s_acquireResult, s_presentResult;  // an answer for the next one, if not success
static int s_presents, s_acquires, s_swapChains;
static std::vector<u32> s_shown;           // the last image presented
static u32 s_shownWidth, s_shownHeight;
static bool s_noTransfer;                  // a surface whose images can only be drawn to

static PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR s_getCapabilities;
static PFN_vkAcquireNextImageKHR s_acquire;
static PFN_vkQueuePresentKHR s_present;
static PFN_vkCreateSwapchainKHR s_createSwapChain;

static VkResult VKAPI_PTR Capabilities(VkPhysicalDevice gpu, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR *caps)
{
	const VkResult result = s_getCapabilities(gpu, surface, caps);
	caps->currentExtent = s_window;
	if (!s_window.width)
		caps->minImageExtent = caps->maxImageExtent = s_window;  // as Windows says of a minimised window
	if (s_noTransfer)
		caps->supportedUsageFlags = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	return result;
}

static VkResult VKAPI_PTR CreateSwapChain(VkDevice device, const VkSwapchainCreateInfoKHR *info, const VkAllocationCallbacks *a,
	VkSwapchainKHR *out)
{
	VkSwapchainCreateInfoKHR copied = *info;
	CHECK(info->imageExtent.width && info->imageExtent.height, "a swap chain without an area");
	CHECK(!s_noTransfer || !(info->imageUsage & VK_IMAGE_USAGE_TRANSFER_DST_BIT), "a usage the surface doesn't have");
	copied.imageUsage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;  // to read what is shown
	s_swapChains++;
	return s_createSwapChain(device, &copied, a, out);
}

static VkResult VKAPI_PTR Acquire(VkDevice device, VkSwapchainKHR chain, uint64_t timeout, VkSemaphore semaphore, VkFence fence,
	uint32_t *index)
{
	s_acquires++;
	const VkResult answer = s_acquireResult;
	s_acquireResult = VK_SUCCESS;
	return answer != VK_SUCCESS ? answer : s_acquire(device, chain, timeout, semaphore, fence, index);
}

static VkResult VKAPI_PTR Present(VkQueue queue, const VkPresentInfoKHR *info)
{
	s_presents++;
	vk.DeviceWaitIdle(gfxVk.device);
	const GfxVkImage *image = &gfxVk.swap.images[info->pImageIndices[0]];
	s_shownWidth = image->extent.width;
	s_shownHeight = image->extent.height;
	s_shown.assign(s_shownWidth * s_shownHeight, 0);
	GfxVkBuffer buffer;
	CHECK(GfxVkBuffer_Create(&buffer, s_shown.size() * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true), "%s", gfxVk.error);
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
	GfxVkImage shown = *image;
	shown.layout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
	GfxVkImage_Transition(cmd, &shown, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
	VkBufferImageCopy region = {};
	region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
	region.imageExtent = image->extent;
	vk.CmdCopyImageToBuffer(cmd, shown.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer.buffer, 1, &region);
	GfxVkImage_Transition(cmd, &shown, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
	vk.EndCommandBuffer(cmd);
	VkCommandBufferSubmitInfo cmdInfo = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
	cmdInfo.commandBuffer = cmd;
	VkSubmitInfo2 submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
	submit.commandBufferInfoCount = 1;
	submit.pCommandBufferInfos = &cmdInfo;
	vk.QueueSubmit2(gfxVk.queue, 1, &submit, VK_NULL_HANDLE);
	vk.DeviceWaitIdle(gfxVk.device);
	memcpy(s_shown.data(), buffer.allocation.mapped, s_shown.size() * 4);
	vk.DestroyCommandPool(gfxVk.device, pool, nullptr);
	GfxVkBuffer_Destroy(&buffer);
	const VkResult answer = s_presentResult;
	s_presentResult = VK_SUCCESS;
	const VkResult result = s_present(queue, info);
	return answer != VK_SUCCESS ? answer : result;
}

static VkRendererParms s_parms;

static void Reset(const char *what)
{
	const char *error = "";
	CHECK(VkRenderer_Reset(&s_parms, &error), "%s: reset: %s", what, error);
}

// What the back buffer is drawn with here: a colour for each pixel, by single-pixel clears of its corners and bands.
static u32 Pattern(u32 x, u32 y, u32 width, u32 height)
{
	if (y < height / 2)
		return x < width / 2 ? 0xFF102030u : 0xFFF08040u;
	return x < width / 4 ? 0x00FF01FEu : 0x80337FCCu;
}

static VkTexture *s_back;

static void DrawPattern()
{
	const int w = (int)s_parms.width, h = (int)s_parms.height;
	VkTargets_SetColor(0, s_back, w, h);
	const RECT rects[4] = {{0, 0, w / 2, h / 2}, {w / 2, 0, w, h / 2}, {0, h / 2, w / 4, h}, {w / 4, h / 2, w, h}};
	for (const RECT &r : rects)
		CHECK(VkTargets_Clear(1, &r, 1, Pattern(r.left, r.top, w, h), 0, 0, false), "clear");
}

// The back buffer shown as it is, every byte.
static void CheckShown(const char *what)
{
	CHECK(s_shownWidth == s_parms.width && s_shownHeight == s_parms.height, "%s: shown at %ux%u", what, s_shownWidth, s_shownHeight);
	u32 wrong = 0;
	for (u32 i = 0; i < s_shown.size(); i++)
	{
		const u32 want = Pattern(i % s_shownWidth, i / s_shownWidth, s_shownWidth, s_shownHeight);
		if (s_shown[i] != want && !wrong++)
			CHECK(false, "%s: pixel %u, %u is %08X, not %08X", what, i % s_shownWidth, i / s_shownWidth, s_shown[i], want);
	}
}

static int Channel(u32 color, u32 shift) { return (int)(color >> shift & 255); }

// The back buffer stretched over the window with a linear filter: each window pixel's centre taken into the back buffer, and
// the four texels around it weighed.
static void CheckStretched(const char *what)
{
	const u32 w = s_parms.width, h = s_parms.height;
	CHECK(s_shownWidth == s_window.width && s_shownHeight == s_window.height, "%s: %ux%u", what, s_shownWidth, s_shownHeight);
	int worst = 0;
	for (u32 y = 0; y < s_shownHeight; y++)
	{
		for (u32 x = 0; x < s_shownWidth; x++)
		{
			const double u = (x + 0.5) * w / s_shownWidth - 0.5, v = (y + 0.5) * h / s_shownHeight - 0.5;
			const int x0 = (int)floor(u), y0 = (int)floor(v);
			for (u32 shift = 0; shift < 24; shift += 8)
			{
				double sum = 0;
				for (int k = 0; k < 4; k++)
				{
					const int tx = x0 + (k & 1), ty = y0 + (k >> 1);
					const double weight = (k & 1 ? u - x0 : 1 - (u - x0)) * (k >> 1 ? v - y0 : 1 - (v - y0));
					const u32 cx = tx < 0 ? 0 : tx >= (int)w ? w - 1 : tx, cy = ty < 0 ? 0 : ty >= (int)h ? h - 1 : ty;
					sum += weight * Channel(Pattern(cx, cy, w, h), shift);
				}
				const int off = abs(Channel(s_shown[y * s_shownWidth + x], shift) - (int)lround(sum));
				worst = off > worst ? off : worst;
			}
		}
	}
	CHECK(worst <= 2, "%s: a pixel is off by %d", what, worst);  // the filter's weights have 8 bits
}

static void Start()
{
	s_parms.width = 64;
	s_parms.height = 48;
	s_parms.d3dFormat = 0x15;
	s_parms.validation = true;
	s_parms.surfaceExtension = "VK_EXT_headless_surface";
	const char *error = "";
	// one the renderer can't make, then another: the game tries settings until some work
	VkRendererParms bad = s_parms;
	bad.multiSampleType = 3;
	CHECK(!VkRenderer_Start(&bad, &error) && *error && !gfxVk.instance && !VkRenderer_Device(), "3 samples were taken");
	CHECK(!VkRecording(), "a frame without a renderer");
	if (!VkRenderer_Start(&s_parms, &error))
	{
		printf("FAIL start: %s\n", error);
		exit(1);
	}
	CHECK(VkRenderer_Device(), "no device to compare with null");
	s_getCapabilities = vk.GetPhysicalDeviceSurfaceCapabilitiesKHR;
	s_acquire = vk.AcquireNextImageKHR;
	s_present = vk.QueuePresentKHR;
	s_createSwapChain = vk.CreateSwapchainKHR;
	vk.GetPhysicalDeviceSurfaceCapabilitiesKHR = Capabilities;
	vk.AcquireNextImageKHR = Acquire;
	vk.QueuePresentKHR = Present;
	vk.CreateSwapchainKHR = CreateSwapChain;
	Reset("the first");
	s_back = VkRenderer_BackBuffer();
}

static void TestShown()
{
	VkFrame_Present();  // nothing drawn: a new back buffer is black
	for (u32 pixel : s_shown)
		CHECK((pixel & 0xFFFFFF) == 0, "a new back buffer shows %08X", pixel);
	DrawPattern();
	VkFrame_Present();
	CheckShown("as it is");
	for (int i = 0; i < 5; i++)
		VkFrame_Present();  // through every image and frame slot: the back buffer keeps its content
	CheckShown("again");
	CHECK(s_presents == 7, "%d presents", s_presents);
	// work between presents that is never shown
	const u64 frame = gfxVk.frameNumber;
	VkRecording();
	VkFrame_Submit();
	VkFrame_Submit();
	CHECK(gfxVk.frameNumber == frame + 1 && s_presents == 7, "a frame ended without showing it was shown");
}

static void TestWindow()
{
	s_window = {150, 77};
	s_acquireResult = VK_ERROR_OUT_OF_DATE_KHR;
	int chains = s_swapChains;
	VkFrame_Present();
	CHECK(s_swapChains == chains + 1, "%d swap chains for a new size", s_swapChains - chains);
	CheckStretched("a larger window");
	s_window = {40, 30};
	s_presentResult = VK_SUBOPTIMAL_KHR;
	VkFrame_Present();  // still the old size
	CHECK(s_shownWidth == 150, "the size changed before the window said so");
	VkFrame_Present();
	CheckStretched("a smaller window");
	// suboptimal without another size: no reason for a new swap chain
	chains = s_swapChains;
	s_presentResult = VK_SUBOPTIMAL_KHR;
	VkFrame_Present();
	VkFrame_Present();
	CHECK(s_swapChains == chains, "a new swap chain for nothing");

	// minimised
	s_window = {0, 0};
	s_presentResult = VK_ERROR_OUT_OF_DATE_KHR;
	VkFrame_Present();
	const int presents = s_presents, acquires = s_acquires;
	const u64 frame = gfxVk.frameNumber;
	for (int i = 0; i < 4; i++)
		VkFrame_Present();
	CHECK(s_presents == presents && s_acquires == acquires, "a minimised window was presented to");
	CHECK(gfxVk.frameNumber == frame + 4 && s_swapChains == chains, "frames stopped while minimised");
	DrawPattern();
	s_window = {64, 48};
	VkFrame_Present();
	CHECK(s_presents == presents + 1, "the window came back and nothing was shown");
	CheckShown("back from minimised");

	// the surface goes on changing: this frame isn't shown, and nothing fails
	for (int i = 0; i < 2; i++)
	{
		s_window.width ^= 2;
		s_acquireResult = VK_ERROR_OUT_OF_DATE_KHR;
		VkFrame_Present();
	}
	s_window = {64, 48};
	Reset("back to its size");
}

static void TestGamma()
{
	D3DGAMMARAMP ramp;
	for (u32 i = 0; i < 256; i++)
	{
		ramp.red[i] = (unsigned short)(65535 - i * 257);
		ramp.green[i] = (unsigned short)(i * i);
		ramp.blue[i] = (unsigned short)(i << 8 | 0x7F);
	}
	const auto check = [&](const char *what, bool applied) {
		DrawPattern();
		VkFrame_Present();
		if (!applied)
			return CheckShown(what);
		u32 wrong = 0;
		for (u32 i = 0; i < s_shown.size(); i++)
		{
			const u32 from = Pattern(i % 64, i / 64, 64, 48);
			const u32 want = (u32)(ramp.red[from >> 16 & 255] >> 8) << 16 | (u32)(ramp.green[from >> 8 & 255] >> 8) << 8
				| (u32)(ramp.blue[from & 255] >> 8);
			if ((s_shown[i] & 0xFFFFFF) != want && !wrong++)
				CHECK(false, "%s: %08X became %08X, not %06X", what, from, s_shown[i], want);
		}
	};
	// Direct3D 9 changes the display's ramp only for a fullscreen game
	VkRenderer_SetGammaRamp(&ramp);
	check("a ramp in a window", false);
	s_parms.fullscreen = true;
	Reset("fullscreen");
	check("a ramp in fullscreen", true);
	for (u32 i = 0; i < 256; i++)
		ramp.green[i] = (unsigned short)(i < 128 ? 0x1234 : 0xFEDC);
	VkRenderer_SetGammaRamp(&ramp);
	check("another ramp", true);
	// the ramp isn't part of the back buffer: a screenshot of it has the game's own colours
	const std::vector<u32> back = Pixels(s_back);
	CHECK(back[0] == Pattern(0, 0, 64, 48), "the back buffer went through the ramp: %08X", back[0]);
	s_parms.multiSampleType = 4;
	Reset("fullscreen with 4 samples");
	check("a ramp and 4 samples", true);
	s_parms.multiSampleType = 0;
	for (u32 i = 0; i < 256; i++)
		ramp.red[i] = ramp.green[i] = ramp.blue[i] = (unsigned short)(i << 8);
	Reset("fullscreen, one sample");
	VkRenderer_SetGammaRamp(&ramp);
	check("the identity", true);
	s_parms.fullscreen = false;
	Reset("a window again");
	check("a window again", false);

	// a surface that can only be drawn to
	s_noTransfer = true;
	Reset("no transfers");
	check("an image only drawn to", false);
	s_noTransfer = false;
	Reset("transfers");
}

// A slanted edge over 4 samples: how many of a pixel's samples are inside, at the places Vulkan and Direct3D share.
static void TestSamples()
{
	s_parms.multiSampleType = 4;
	Reset("4 samples");
	CHECK(s_back->image.samples == VK_SAMPLE_COUNT_4_BIT, "samples");
	VkTargets_SetColor(0, s_back, 64, 48);
	VkTargets_Clear(1, nullptr, 0, 0xFF000000, 0, 0, false);
	const Vertex v[3] = {{-1, 1, 0, 1, 1, 1, 1, 1}, {0.7f, 1, 0, 1, 1, 1, 1, 1}, {-1, -0.9f, 0, 1, 1, 1, 1, 1}};
	Draw(v, 3);
	VkFrame_Present();
	static const double places[4][2] = {{0.375, 0.125}, {0.875, 0.375}, {0.125, 0.625}, {0.625, 0.875}};
	u32 wrong = 0, partial = 0;
	for (u32 y = 0; y < 48; y++)
	{
		for (u32 x = 0; x < 64; x++)
		{
			int inside = 0;
			bool close = false;
			for (const auto &place : places)
			{
				// Direct3D 9's pixel centres: all of the drawing is half a pixel right and down
				const double nx = (x + place[0] - 0.5) / 32 - 1, ny = 1 - (y + place[1] - 0.5) / 24;
				const double edge = (nx + 1) / 1.7 + (1 - ny) / 1.9 - 1;
				inside += edge < 0 && nx >= -1 && ny <= 1;
				close |= fabs(edge) < 1e-3 || fabs(nx + 1) < 1e-3 || fabs(ny - 1) < 1e-3;
			}
			partial += inside && inside < 4;
			const int got = Channel(s_shown[y * 64 + x], 8);
			if (!close && abs(got - inside * 255 / 4) > 1 && !wrong++)
				CHECK(false, "pixel %u, %u: %d, with %d of 4 samples inside", x, y, got, inside);
		}
	}
	CHECK(partial > 40, "only %u pixels partly covered", partial);
	s_window = {100, 60};
	DrawPattern();
	s_acquireResult = VK_ERROR_OUT_OF_DATE_KHR;
	VkFrame_Present();
	CheckStretched("4 samples, stretched");
	s_window = {64, 48};
	s_parms.multiSampleType = 0;
	Reset("one sample");
	CHECK(VkRenderer_SampleCount(0) == 1 && VkRenderer_SampleCount(1) == 1 && VkRenderer_SampleCount(4) == 4
		&& !VkRenderer_SampleCount(3) && !VkRenderer_SampleCount(6) && !VkRenderer_SampleCount(64), "sample counts");
}

int main()
{
	Start();
	MakeDrawing();
	TestShown();
	TestWindow();
	TestGamma();
	TestSamples();
	s_parms.width = 96;
	s_window = {96, 48};
	Reset("another size");
	DrawPattern();
	VkFrame_Present();
	CheckShown("another size");
	VkFrame_Present();
	VkFrame_Present();
	const u64 before = GfxVkMemory_BytesInUse();
	for (int i = 0; i < 6; i++)
	{
		Reset("again");
		DrawPattern();
		VkFrame_Present();
	}
	VkFrame_Present();
	VkFrame_Present();
	CHECK(GfxVkMemory_BytesInUse() == before, "resets leak: %llu bytes, %llu before", GfxVkMemory_BytesInUse(), before);
	VkRenderer_WaitIdle();
	FreeDrawing();
	VkRenderer_Stop();
	VkRenderer_Stop();
	CHECK(!gfxVk.device && !GfxVkMemory_BytesInUse() && !GfxVkMemory_BytesReserved(), "memory left: %llu", GfxVkMemory_BytesInUse());
	CHECK(s_texturesAlive == 0, "textures left");
	// and once more, from nothing
	const char *error = "";
	CHECK(VkRenderer_Start(&s_parms, &error), "a second start: %s", error);
	VkFrame_Present();
	VkRenderer_Stop();
	printf("frame: %d failure(s), %d presents\n", s_failures, s_presents);
	return s_failures != 0;
}
