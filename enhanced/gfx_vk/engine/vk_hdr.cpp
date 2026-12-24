// HDR (vk_hdr.h): the scene brighter than white where the game's own colours are, shown as such.

#include <string.h>

#include "gfx_wide.h"
#include "vk_hdr.h"
#include "vk_platform.h"
#include "vk_present.h"
#include "gfx_d3d/r_init.h"
#include "gfx_d3d/r_rendertarget.h"
#include "qcommon/dvar.h"

static const dvar_t *r_hdr, *r_hdrPaperWhite, *r_hdrInterfaceWhite, *r_hdrPeak;

enum Told : u32 { TOLD_ON = 1, TOLD_MONITOR = 2, TOLD_GPU = 4, TOLD_SURFACE = 8 };
static u32 s_told;
static bool s_asked;               // the next swap chain was asked to show HDR
static GfxVkHdrRange s_range;      // as last given to the driver

static struct
{
	unsigned short colors[256][4];
	bool changes, isNew;
	GfxVkImage image;
} s_ramp;

void VkHdr_RegisterDvars()
{
	r_hdr = Dvar_RegisterBool("r_hdr", false, DVAR_ARCHIVE, "HDR output (Vulkan, with HDR on for the monitor in Windows)");
	r_hdrPaperWhite = Dvar_RegisterFloat("r_hdrPaperWhite", 200.0f, 80.0f, 500.0f, DVAR_ARCHIVE,
		"HDR: how bright the scene's white is, in nits (cd/m2)");
	r_hdrInterfaceWhite = Dvar_RegisterFloat("r_hdrInterfaceWhite", 200.0f, 80.0f, 500.0f, DVAR_ARCHIVE,
		"HDR: how bright the interface's white is, in nits (cd/m2)");
	r_hdrPeak = Dvar_RegisterFloat("r_hdrPeak", 0.0f, 0.0f, 10000.0f, DVAR_ARCHIVE,
		"HDR: the brightest highlights, in nits (cd/m2); 0 is what the monitor says it can show");
}

bool VkHdr_Wanted()
{
	return r_hdr && r_hdr->current.enabled;
}

bool VkHdr_Expected()
{
	return VkHdr_Wanted() && VkHdrMonitor_Get().hdr && GfxVkWide_Supported() && GfxVkPresent_OffersHdr();
}

static void Tell(Told what, const char *text)
{
	if (!(s_told & what))
		GfxVkPlatform_Log(text);
	s_told |= what;
}

void VkHdr_Target(VkTexture *texture)
{
	if (!gfxVk.wideTargets || !texture || texture->image.wide || !texture->image.image || !VkHdr_GetsSecond(texture))
		return;
	// all of them with the first, which is the back buffer's in the menus: nothing is left to be made in a match
	for (int i = 0; i < 10; i++)
	{
		VkTexture *target = gfxRenderTargets[i].color ? VkTextureOf(gfxRenderTargets[i].color) : nullptr;
		if (target && target->image.image && !target->image.wide && VkHdr_GetsSecond(target)
			&& !(GfxVkWide_Attach(VkRecording(), &target->image) && GfxVkWide_Prepare(VkRecording(), VkCommands(), &target->image)))
			Tell(TOLD_GPU, gfxVk.error);
	}
}

// How bright 1 is in the picture as it is shown: the interface's white, which the scene is brought to as it ends.
void VkHdr_EndScene(bool any)
{
	GfxVkImage *target = &VkTextureOf(gfxRenderTargets[1].color)->image;
	if (any && gfxVk.wideTargets && target->wide)
		GfxVkWide_Settle(VkRecording(), VkCommands(), target, r_hdrPaperWhite->current.value / r_hdrInterfaceWhite->current.value);
	gfxVk.wideInterface = true;
}

// ---- showing it --------------------------------------------------------------------------------------------
void VkHdr_SetGammaRamp(const D3DGAMMARAMP *ramp, bool changes)
{
	const unsigned short *const colors[3] = {ramp->red, ramp->green, ramp->blue};
	for (u32 i = 0; i < 256; i++)
		for (u32 color = 0; color < 3; color++)
			s_ramp.colors[i][color] = colors[color][i];
	s_ramp.changes = changes;
	s_ramp.isNew = true;
}

// The ramp with all its 16 bits, which 10 bits of PQ show.
static GfxVkImage *RampImage()
{
	GfxVkImage *image = &s_ramp.image;
	if (!image->image)
	{
		GfxVkImageParms parms = {};
		parms.format = VK_FORMAT_R16G16B16A16_UNORM;
		parms.width = 256;
		parms.height = parms.depth = parms.mipLevels = parms.arrayLayers = 1;
		parms.samples = VK_SAMPLE_COUNT_1_BIT;
		parms.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		if (!GfxVkImage_Create(image, &parms))
			return nullptr;
		s_ramp.isNew = true;
	}
	if (s_ramp.isNew)
	{
		GfxVkUpload upload;
		if (!GfxVkUpload_Alloc(sizeof(s_ramp.colors), 8, &upload))
			return nullptr;
		memcpy(upload.data, s_ramp.colors, sizeof(s_ramp.colors));
		const VkCommandBuffer commands = VkCommands();
		GfxVkImage_Transition(commands, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
		VkBufferImageCopy region = {};
		region.bufferOffset = upload.offset;
		region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
		region.imageExtent = {256, 1, 1};
		vk.CmdCopyBufferToImage(commands, upload.buffer, image->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
		s_ramp.isNew = false;
	}
	return image;
}

static GfxVkHdrRange Range()
{
	const VkHdrMonitor monitor = VkHdrMonitor_Get();
	GfxVkHdrRange range;
	const float asked = r_hdrPeak->current.value;
	range.peak = asked > 0.0f ? asked : monitor.peak > 0.0f ? monitor.peak : 1000.0f;
	range.black = monitor.black;
	range.fullFrame = monitor.fullFrame > 0.0f && monitor.fullFrame < range.peak ? monitor.fullFrame : range.peak;
	return range;
}

bool VkHdr_Show(GfxVkImage *backBuffer, GfxVkImage *to)
{
	const float scene = r_hdrPaperWhite->current.value, interface = r_hdrInterfaceWhite->current.value;
	GfxVkWideOutput output = {};
	output.pq = GfxVkPresent_Output() == GFXVK_OUTPUT_PQ;
	output.white = interface;
	output.start = scene > interface ? scene : interface;  // white itself is never bent
	output.peak = Range().peak;
	output.ramp = VkRenderer_ShowsGammaRamp() && s_ramp.changes ? RampImage() : nullptr;
	return GfxVkWide_Show(VkRecording(), VkCommands(), backBuffer, to, &output);
}

void VkHdr_NextFrame()
{
	gfxVk.wideInterface = false;
	if (!gfxVk.hasSwapChain || !r_hdr)
		return;
	bool wanted = VkHdr_Wanted();
	if (wanted && !VkHdrMonitor_Get().hdr)
	{
		Tell(TOLD_MONITOR, "HDR: Windows doesn't send this monitor HDR (Settings, System, Display): shown as SDR");
		wanted = false;
	}
	if (wanted && !GfxVkWide_Supported())
	{
		Tell(TOLD_GPU, "HDR: the GPU can't blend in float targets: shown as SDR");
		wanted = false;
	}
	const GfxVkHdrRange range = Range();
	if (wanted != s_asked)
	{
		GfxVkPresent_SetHdr(wanted ? &range : nullptr);
		__atomic_store_n(&gfxVk.swap.stale, true, __ATOMIC_RELEASE);  // the next frame makes the one that shows it
		s_asked = wanted;
	}
	else if (wanted && memcmp(&range, &s_range, sizeof(range)))
	{
		GfxVkPresent_SetRange(&range);
	}
	s_range = range;
	if (gfxVk.swap.stale)
		return;
	const bool on = wanted && GfxVkPresent_Output() != GFXVK_OUTPUT_SDR;
	if (wanted && !on)
		Tell(TOLD_SURFACE, "HDR: the graphics driver has no HDR format for this window: shown as SDR");
	if (on)
		Tell(TOLD_ON, GfxVkPresent_Output() == GFXVK_OUTPUT_PQ ? "HDR: on, HDR10 (ST 2084)" : "HDR: on, scRGB");
	if (!on && gfxVk.wideTargets)
		for (int i = 0; i < 15; i++)
			if (gfxRenderTargets[i].color)
				GfxVkWide_Detach(&VkTextureOf(gfxRenderTargets[i].color)->image);
	gfxVk.wideTargets = on;
}

void VkHdr_Stop()
{
	GfxVkImage_Destroy(&s_ramp.image);
	GfxVkWide_Shutdown();
	s_asked = false;
}
