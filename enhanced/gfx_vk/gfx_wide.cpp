// Render targets that keep what is brighter than white (gfx_wide.h).

#include <string.h>

#include "gfx_wide.h"
#include "gfx_wide_shaders.h"
#include "vk_platform.h"

static const VkFormat WIDE = GFXVK_WIDE_FORMAT;

static struct
{
	GfxVkShader *settle, *linear, *pq, *scrgb;
	GfxVkImage base, wide;         // a target's two images with one sample, while they are read
} s;

bool GfxVkWide_Supported()
{
	const VkFormatFeatureFlags wanted = VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT | VK_FORMAT_FEATURE_BLIT_SRC_BIT
		| VK_FORMAT_FEATURE_BLIT_DST_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
	VkFormatProperties properties;
	vk.GetPhysicalDeviceFormatProperties(gfxVk.gpu, WIDE, &properties);
	return gfxVk.enabled.independentBlend && (properties.optimalTilingFeatures & wanted) == wanted;
}

static bool MakeImage(GfxVkImage *image, VkFormat format, const GfxVkImage *like, VkSampleCountFlagBits samples)
{
	if (image->image && image->format == format && image->extent.width == like->extent.width
		&& image->extent.height == like->extent.height && image->samples == samples)
		return true;
	GfxVkImage_Destroy(image);
	GfxVkImageParms parms = {};
	parms.format = format;
	parms.width = like->extent.width;
	parms.height = like->extent.height;
	parms.depth = parms.mipLevels = parms.arrayLayers = 1;
	parms.samples = samples;
	parms.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
		| VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	return GfxVkImage_Create(image, &parms);
}

bool GfxVkWide_Attach(GfxDevice *device, GfxVkImage *target)
{
	if (target->wide)
		return true;
	GfxVkWide *wide = (GfxVkWide *)GfxVkPlatform_Alloc(sizeof(GfxVkWide));
	if (!wide || !MakeImage(&wide->color, WIDE, target, target->samples))
	{
		GfxVkPlatform_Free(wide);
		return false;
	}
	const float black[4] = {0, 0, 0, 1};
	device->ClearColor(&wide->color, black);
	target->wide = wide;
	return true;
}

void GfxVkWide_Detach(GfxVkImage *target)
{
	GfxVkWide *wide = target->wide;
	if (!wide)
		return;
	target->wide = nullptr;
	GfxVkImage_Destroy(&wide->color);
	GfxVkImage_Destroy(&wide->linear);
	GfxVkPlatform_Free(wide);
}

static GfxVkShader *Shader(GfxVkShader **shader, const u32 *tokens, u32 size)
{
	if (!*shader)
		*shader = GfxVkShader_FromSm3(tokens, size / 4);
	return *shader;
}
#define SHADER(name, tokens) Shader(&s.name, tokens, sizeof(tokens))

static VkRect2D All(const GfxVkImage *image)
{
	return {{0, 0}, {image->extent.width, image->extent.height}};
}

// An image with one sample a pixel: itself, or resolved into `into`.
static GfxVkImage *OneSample(GfxDevice *device, GfxVkImage *image, GfxVkImage *into)
{
	if (image->samples == VK_SAMPLE_COUNT_1_BIT)
		return image;
	const VkRect2D all = All(image);
	return MakeImage(into, image->format, image, VK_SAMPLE_COUNT_1_BIT) && device->CopyRect(image, &all, into, &all, VK_FILTER_NEAREST)
		? into : nullptr;
}

static bool DrawLinear(VkCommandBuffer cmd, GfxVkImage *from, GfxVkImage *to)
{
	GfxVkPass pass = {};
	pass.to = to;
	pass.shader = SHADER(linear, s_linear);
	pass.textures[0] = from;
	if (!pass.shader || !MakeImage(to, WIDE, from, VK_SAMPLE_COUNT_1_BIT))
		return false;
	pass.toRect = pass.fromRect = All(to);
	return GfxVkCopy_Pass(cmd, &pass);
}

bool GfxVkWide_Linear(VkCommandBuffer cmd, GfxVkImage *target, bool *recorded)
{
	GfxVkWide *wide = target->wide;
	*recorded = !wide->linearMade;
	return wide->linearMade || (wide->linearMade = DrawLinear(cmd, &wide->color, &wide->linear));
}

bool GfxVkWide_Settle(GfxDevice *device, VkCommandBuffer cmd, GfxVkImage *target, float white)
{
	GfxVkWide *wide = target->wide;
	device->EndPass();
	const VkRect2D all = All(target);
	GfxVkPass pass = {};
	pass.shader = SHADER(settle, s_settle);
	pass.textures[0] = OneSample(device, target, &s.base);
	// read from a copy: it is written
	if (!pass.shader || !pass.textures[0] || !MakeImage(&s.wide, WIDE, target, VK_SAMPLE_COUNT_1_BIT)
		|| !device->CopyRect(&wide->color, &all, &s.wide, &all, VK_FILTER_NEAREST))
		return false;
	pass.textures[1] = &s.wide;
	pass.to = &wide->color;
	pass.toRect = pass.fromRect = all;
	// graded: the 8 bits are what the post effect made of the scene cut at white, no measure for what it made of more
	const float step = wide->graded ? 65504.0f : 0.5f / 255.0f;
	const float constants[4] = {step, wide->graded ? 65504.0f : 1.0f - 0.25f / 255.0f, white, 0};
	memcpy(pass.constants, constants, sizeof(constants));
	pass.constantCount = 1;
	const bool done = GfxVkCopy_Pass(cmd, &pass);
	device->Continue(cmd);
	wide->settled = done;
	wide->linearMade = false;
	return done;
}

bool GfxVkWide_Prepare(GfxDevice *device, VkCommandBuffer cmd, GfxVkImage *target)
{
	if (!GfxVkWide_Settle(device, cmd, target, 1.0f))
		return false;
	// into the image the settling read from, which nothing needs any more
	const bool done = target->samples != VK_SAMPLE_COUNT_1_BIT || DrawLinear(cmd, &target->wide->color, &s.wide);
	device->Continue(cmd);
	return done;
}

bool GfxVkWide_Copy(GfxDevice *device, VkCommandBuffer cmd, const GfxVkCopy *copy)
{
	GfxVkImage *from = copy->from, *to = copy->to;
	if (!to->wide)
		return true;
	bool done;
	if (from->wide)
	{
		if (!from->wide->settled && !gfxVk.wideInterface && !GfxVkWide_Settle(device, cmd, from, 1.0f))
			return false;
		// of several samples and stretched, or onto several: by way of one
		GfxVkCopy wide = *copy;
		wide.from = &from->wide->color;
		wide.to = &to->wide->color;
		const bool same = copy->fromRect.extent.width == copy->toRect.extent.width
			&& copy->fromRect.extent.height == copy->toRect.extent.height;
		if (from->samples != VK_SAMPLE_COUNT_1_BIT && !same)
			wide.from = OneSample(device, wide.from, &s.wide);
		done = wide.from && GfxVkCopy_Rect(device, cmd, &wide, false);
	}
	else
	{
		GfxVkCopy wide = *copy;
		wide.to = &to->wide->color;
		wide.ramp = nullptr;
		done = GfxVkCopy_Rect(device, cmd, &wide, false);
	}
	to->wide->settled = done;
	to->wide->graded = false;
	to->wide->linearMade = false;
	return done;
}

bool GfxVkWide_Show(GfxDevice *device, VkCommandBuffer cmd, GfxVkImage *target, GfxVkImage *to, const GfxVkWideOutput *output)
{
	device->EndPass();
	GfxVkPass pass = {};
	pass.shader = output->pq ? SHADER(pq, s_show_pq) : SHADER(scrgb, s_show_scrgb);
	pass.textures[0] = target->wide ? OneSample(device, &target->wide->color, &s.wide) : OneSample(device, target, &s.base);
	if (!pass.shader || !pass.textures[0])
		return false;
	pass.textures[1] = output->ramp;
	pass.to = to;
	pass.toRect = All(to);
	pass.fromRect = All(target);
	pass.linear = to->extent.width != target->extent.width || to->extent.height != target->extent.height;
	const float peak = output->peak;
	const float start = output->start < peak ? output->start : peak * 0.999f;
	const float constants[8] = {output->white / 10000.0f, start / 10000.0f, peak / 10000.0f,
		10000.0f / (peak - start) * 1.442695041f,  // the shader's exp is a power of 2, not e
		output->ramp ? 1.0f : -1.0f, 0, 0, 0};
	memcpy(pass.constants[0], constants, 16);
	memcpy(pass.constants[4], constants + 4, 16);
	pass.constantCount = 5;
	const bool done = GfxVkCopy_Pass(cmd, &pass);
	device->Continue(cmd);
	return done;
}

void GfxVkWide_Shutdown()
{
	GfxVkShader *const shaders[] = {s.settle, s.linear, s.pq, s.scrgb};
	for (GfxVkShader *shader : shaders)
		if (shader)
			GfxVkShader_Destroy(shader);
	GfxVkImage_Destroy(&s.base);
	GfxVkImage_Destroy(&s.wide);
	memset(&s, 0, sizeof(s));
}
