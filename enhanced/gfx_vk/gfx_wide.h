// gfx_vk/gfx_wide.h: render targets that keep what is brighter than white, for HDR.
//
// The game draws into targets of 8 bits a colour, which cut everything at white, and blends there in two ways: most draws
// with the colours as stored (sRGB's curve on), some with the target decoded (D3DRS_SRGBWRITEENABLE). No format of floats has
// both, so with floats in the targets' place the picture would look different. Instead a target keeps its 8 bits, exactly as
// without HDR, and gets a second image of floats beside it (GfxVkImage::wide) with the same colours unclamped, the curve going
// on past 1. Every draw writes both, by the same shader, blended alike. The draws that blend decoded are off in the second one,
// and so is whatever was blended over a sum that the first had cut: so before the wide image is used it is settled. Where the 8 bits
// aren't at white the wide value may differ from them by half a step only, what 8 bits lose; where they are, it says how much
// brighter than white the scene was there. Draws that read a target (the post effects) run twice, once on each kind.
//
// Nothing here is recorded, and no image made, unless gfxVk.wideTargets is set.
#pragma once

#include "gfx_copy.h"

struct GfxVkWide
{
	GfxVkImage color;              // R16G16B16A16_SFLOAT, as many samples as the target
	GfxVkImage linear;             // the same without the curve, for reads that want it gone (D3DSAMP_SRGBTEXTURE); made when read
	bool linearMade;               // it is what `color` is now
	bool settled;                  // `color` is within half a step of the 8 bits wherever they aren't white
	bool graded;                   // a post effect has written it from settled images: it may be brighter than the 8 bits everywhere
};

bool GfxVkWide_Supported();
// Whether a draw that reads a target can go through twice, once for each kind of image: not when the first time would keep
// the second from passing. Both images then get what the 8 bits give.
inline bool GfxVkWide_DrawsTwice(const GfxVkDepthStencilState *d)
{
	return d && !d->stencilTest && (!d->depthTest || !d->depthWrite || d->depthCompare == VK_COMPARE_OP_ALWAYS
		|| d->depthCompare == VK_COMPARE_OP_LESS_OR_EQUAL || d->depthCompare == VK_COMPARE_OP_GREATER_OR_EQUAL);
}
// Gives the target its second image, black. True when it has one.
bool GfxVkWide_Attach(GfxDevice *device, GfxVkImage *target);
// Starts a second image off with what the 8 bits have. It takes the passes the first scene will need, so their pipelines are
// made now, as HDR goes on, and not in the middle of a match.
bool GfxVkWide_Prepare(GfxDevice *device, VkCommandBuffer cmd, GfxVkImage *target);
void GfxVkWide_Detach(GfxVkImage *target);
// The `linear` image as `color` is now. Records a pass of its own: the caller's bindings have to be given again when *recorded.
bool GfxVkWide_Linear(VkCommandBuffer cmd, GfxVkImage *target, bool *recorded);
// Settles a target. `white` is how many times brighter 1 is to be from here on (the interface's white against the scene's).
bool GfxVkWide_Settle(GfxDevice *device, VkCommandBuffer cmd, GfxVkImage *target, float white);
// Does for the wide images what a copy between two targets has just done for them.
bool GfxVkWide_Copy(GfxDevice *device, VkCommandBuffer cmd, const GfxVkCopy *copy);

struct GfxVkWideOutput
{
	bool pq;                       // SMPTE ST 2084 in BT.2020, or scRGB
	float white;                   // cd/m2 of 1
	float start, peak;             // highlights are bent towards the peak from `start` on
	GfxVkImage *ramp;              // 256 x 1, linear filtering: the gamma ramp, or null
};
// The finished picture, brought to an image of the swap chain.
bool GfxVkWide_Show(GfxDevice *device, VkCommandBuffer cmd, GfxVkImage *target, GfxVkImage *to, const GfxVkWideOutput *output);
void GfxVkWide_Shutdown();
