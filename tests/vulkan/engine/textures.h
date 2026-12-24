// The least of the textures and buffers (engine.h) that the tests of the frame need, instead of vk_resources_engine.cpp: one
// level, written through the frame's own commands. And a few things to draw and to read back with.
#pragma once

#include <stdlib.h>
#include <string.h>

#include <vector>

#include "check.h"
#include "sm3_spirv.h"
#include "../sm3_asm.cpp"

static int s_texturesAlive;

VkTexture *VkTexture_Create(const VkTextureParms *parms)
{
	VkTexture *texture = (VkTexture *)calloc(1, sizeof(VkTexture));
	GfxVkD3d9Format *format = &texture->format;
	if (!GfxVkD3d9_Format(parms->d3dFormat, format))
	{
		free(texture);
		return nullptr;
	}
	GfxVkImageParms image = {};
	image.format = format->format;
	image.width = parms->width;
	image.height = parms->height;
	image.depth = image.mipLevels = image.arrayLayers = 1;
	image.samples = (VkSampleCountFlagBits)(parms->samples > 1 ? parms->samples : 1);
	image.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	if (parms->usage & 1)
		image.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
	if (parms->usage & 2)
		image.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
	image.components = format->components;
	if (parms->usage & 1)
		image.srgbTargetFormat = format->srgbFormat;
	CHECK(GfxVkImage_Create(&texture->image, &image), "a texture: %s", gfxVk.error);
	texture->d3dFormat = parms->d3dFormat;
	texture->usage = parms->usage;
	texture->pool = parms->pool;
	texture->references = 1;
	if (parms->pool == 2)
		texture->shadow = (u8 *)calloc(1, parms->width * parms->height * format->blockBytes);
	s_texturesAlive++;
	return texture;
}

bool VkTexture_Write(VkTexture *texture, u32, u32, u32 x, u32 y, u32, u32 width, u32 height, u32, const void *texels, u32 pitch, u32)
{
	const VkCommandBuffer cmd = VkCommands();
	GfxVkUpload upload;
	const u32 bytes = texture->format.blockBytes;
	if (!GfxVkUpload_Alloc(width * height * bytes, 16, &upload))
		return false;
	for (u32 row = 0; row < height; row++)
		memcpy((u8 *)upload.data + row * width * bytes, (const u8 *)texels + row * pitch, width * bytes);
	GfxVkImage_Transition(cmd, &texture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	VkBufferImageCopy region = {};
	region.bufferOffset = upload.offset;
	region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
	region.imageOffset = {(int)x, (int)y, 0};
	region.imageExtent = {width, height, 1};
	vk.CmdCopyBufferToImage(cmd, upload.buffer, texture->image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
	return true;
}

void VkTexture_Release(VkTexture *texture)
{
	if (--texture->references)
		return;
	VkTargets_Forget(texture);
	GfxVkImage_Destroy(&texture->image);
	free(texture->shadow);
	free(texture);
	s_texturesAlive--;
}

void VkTexture_AddReference(VkTexture *texture) { texture->references++; }

static int s_flushes;
u32 vkResourcesWaiting;
void VkResources_Flush(VkCommandBuffer)
{
	s_flushes++;
	vkResourcesWaiting = 0;
}
void VkState_SetTexture(u32, IDirect3DBaseTexture9 *) {}

// ---- for the tests ---------------------------------------------------------------------------------------------
inline VkTexture *Texture(u32 width, u32 height, u32 d3dFormat, u32 usage, u32 samples = 1)
{
	VkTextureParms parms = {};
	parms.width = width;
	parms.height = height;
	parms.depth = parms.levels = 1;
	parms.usage = usage;
	parms.d3dFormat = d3dFormat;
	parms.samples = samples;
	return VkTexture_Create(&parms);
}

inline std::vector<u32> Pixels(VkTexture *texture)
{
	std::vector<u32> pixels(texture->image.extent.width * texture->image.extent.height, 0xDEADBEEF);
	CHECK(VkTexture_ReadBack(texture, pixels.data(), texture->image.extent.width * 4), "read back: %s", gfxVk.error);
	return pixels;
}

// One aspect of a depth-stencil texture, as the bytes Vulkan copies it in: 4 a texel for depth (2 for D16), 1 for stencil.
inline std::vector<u8> DepthBytes(VkTexture *texture, VkImageAspectFlagBits aspect, u32 texelBytes)
{
	const u32 width = texture->image.extent.width, height = texture->image.extent.height;
	GfxVkBuffer buffer;
	CHECK(GfxVkBuffer_Create(&buffer, width * height * texelBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true), "%s", gfxVk.error);
	const VkCommandBuffer cmd = VkCommands();
	GfxVkImage_Transition(cmd, &texture->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
	VkBufferImageCopy region = {};
	region.imageSubresource = {(VkImageAspectFlags)aspect, 0, 0, 1};
	region.imageExtent = {width, height, 1};
	vk.CmdCopyImageToBuffer(cmd, texture->image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer.buffer, 1, &region);
	const u64 position = GfxVk_Position();
	VkFrame_Flush();
	CHECK(GfxVk_WaitFor(position), "%s", gfxVk.error);
	const u8 *mapped = (const u8 *)buffer.allocation.mapped;
	std::vector<u8> bytes(mapped, mapped + width * height * texelBytes);
	GfxVkBuffer_Destroy(&buffer);
	return bytes;
}

inline GfxVkShader *Shader(const char *text)
{
	std::string error;
	const std::vector<u32> tokens = Sm3_Assemble(text, &error);
	GfxVkSm3Options options = {};
	GfxVkSm3Shader converted;
	if (tokens.empty() || !GfxVkSm3_Convert(tokens.data(), (u32)tokens.size(), &options, &converted))
	{
		CHECK(false, "%s: %s%s", text, error.c_str(), tokens.empty() ? "" : converted.error);
		return nullptr;
	}
	GfxVkShader *shader = GfxVkShader_CreateSm3(&converted);
	if (shader && converted.colorOutputs == 1)
		CHECK(GfxVkShader_KeepForWide(shader, tokens.data(), (u32)tokens.size(), &options), "out of memory");
	GfxVkSm3_Free(&converted);
	return shader;
}

struct Vertex
{
	float x, y, z, w;
	float r, g, b, a;
};
static GfxVkShader *s_vs, *s_ps;
static const GfxVkVertexLayout *s_layout;

inline void MakeDrawing()
{
	s_vs = Shader("vs_3_0\ndcl_position v0\ndcl_texcoord0 v1\ndcl_position o0\ndcl_texcoord0 o1\nmov o0, v0\nmov o1, v1\n");
	s_ps = Shader("ps_3_0\ndcl_texcoord0 v0\nmov oC0, v0\n");
	GfxVkVertexLayout layout;
	memset(&layout, 0, sizeof(layout));
	layout.attributeCount = 2;
	layout.attributes[0] = {GfxVkSm3_AttributeLocation(0, 0), 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0};
	layout.attributes[1] = {GfxVkSm3_AttributeLocation(5, 0), 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16};
	layout.streamCount = 1;
	s_layout = GfxVkVertexLayout_Create(&layout);
}

inline void FreeDrawing()
{
	GfxVkShader_Destroy(s_vs);
	GfxVkShader_Destroy(s_ps);
	free((void *)s_layout);
}

// Triangles in the targets in force, with everything but targets, viewport and scissor set here. depthTest: less or equal,
// and written; Direct3D's lower depth in front.
inline void Draw(const Vertex *vertices, u32 count, bool depthTest = false)
{
	GfxDevice *device = VkRecording();
	GfxVkD3d9RenderState wanted = {};
	wanted.stateBits[0] = 0x18000800;
	wanted.stateBits[1] = depthTest ? 1 | 3 << 2 : 2;
	wanted.targetAlphaMax = 255;
	wanted.depthSteps = 65536;
	const GfxVkD3d9States *states = GfxVkD3d9_States(&wanted);
	GfxVkUpload upload;
	CHECK(GfxVkUpload_Alloc(count * sizeof(Vertex), 16, &upload), "%s", gfxVk.error);
	memcpy(upload.data, vertices, count * sizeof(Vertex));
	device->SetRenderStates(states->blend, states->depthStencil, states->rasterizer, 0);
	device->SetPixelVariant(&states->pixelVariant);
	device->SetVertexLayout(s_layout);
	device->SetVertexBuffer(0, upload.buffer, upload.offset, sizeof(Vertex));
	device->SetTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST);
	device->SetShader(GFXVK_VS, s_vs);
	device->SetShader(GFXVK_PS, s_ps);
	CHECK(device->Draw(count, 1, 0, 0), "draw: %s", gfxVk.error);
}

// A rectangle of pixels of a viewport width x height at 0, 0, by Direct3D 9's rule: a pixel is covered when its whole
// coordinates are inside, left and top edges included.
inline void DrawRect(float width, float height, float left, float top, float right, float bottom, float z, u32 argb,
	bool depthTest = false)
{
	// half a pixel up and left of the pixels' corners, so that no centre lies on an edge
	const float x0 = (left - 0.5f) / width * 2 - 1, x1 = (right - 0.5f) / width * 2 - 1;
	const float y0 = 1 - (top - 0.5f) / height * 2, y1 = 1 - (bottom - 0.5f) / height * 2;
	const float r = (argb >> 16 & 255) / 255.0f, g = (argb >> 8 & 255) / 255.0f, b = (argb & 255) / 255.0f;
	const float a = (argb >> 24) / 255.0f;
	const Vertex v[6] = {{x0, y0, z, 1, r, g, b, a}, {x1, y0, z, 1, r, g, b, a}, {x0, y1, z, 1, r, g, b, a},
		{x1, y0, z, 1, r, g, b, a}, {x1, y1, z, 1, r, g, b, a}, {x0, y1, z, 1, r, g, b, a}};
	Draw(v, 6, depthTest);
}
