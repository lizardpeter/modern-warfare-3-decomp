// Copies that are drawn (gfx_copy.h).

#include <string.h>

#include "gfx_copy.h"
#include "sm3_spirv.h"
#include "vk_platform.h"

// The build has no shader compiler, but turns Direct3D 9 bytecode into SPIR-V for the game's shaders: these take the same way.
//	vs_3_0; dcl_position v0; dcl_texcoord v1; dcl_position o0; dcl_texcoord o1.xy; mov o0, v0; mov o1.xy, v1
static const u32 s_vertexTokens[] = {
	0xFFFE0300, 0x0200001F, 0x80000000, 0x900F0000, 0x0200001F, 0x80000005, 0x900F0001, 0x0200001F,
	0x80000000, 0xE00F0000, 0x0200001F, 0x80000005, 0xE0030001, 0x02000001, 0xE00F0000, 0x90E40000,
	0x02000001, 0xE0030001, 0x90E40001, 0x0000FFFF,
};
//	ps_3_0; dcl_texcoord v0.xy; dcl_2d s0; texld r0, v0, s0; mov oC0, r0
static const u32 s_plainTokens[] = {
	0xFFFF0300, 0x0200001F, 0x80000005, 0x90030000, 0x0200001F, 0x90000000, 0xA00F0800, 0x03000042,
	0x800F0000, 0x90E40000, 0xA0E40800, 0x02000001, 0x800F0800, 0x80E40000, 0x0000FFFF,
};
// Each of red, green and blue looked up in the ramp, s1: 0 to 1 is taken to the middles of the first and the last of its 256
// texels, (v * 255 + 0.5) / 256.
//	ps_3_0; dcl_texcoord v0.xy; dcl_2d s0; dcl_2d s1; def c0, 0.99609375, 0.001953125, 0.5, 1
//	texld r0, v0, s0; mad r0, r0, c0.x, c0.y
//	mov r1, c0.z; mov r1.x, r0.x; texld r1, r1, s1
//	mov r2, c0.z; mov r2.x, r0.y; texld r2, r2, s1
//	mov r3, c0.z; mov r3.x, r0.z; texld r3, r3, s1
//	mov oC0.x, r1.x; mov oC0.y, r2.y; mov oC0.z, r3.z; mov oC0.w, c0.w
static const u32 s_rampTokens[] = {
	0xFFFF0300, 0x0200001F, 0x80000005, 0x90030000, 0x0200001F, 0x90000000, 0xA00F0800, 0x0200001F,
	0x90000000, 0xA00F0801, 0x05000051, 0xA00F0000, 0x3F7F0000, 0x3B000000, 0x3F000000, 0x3F800000,
	0x03000042, 0x800F0000, 0x90E40000, 0xA0E40800, 0x04000004, 0x800F0000, 0x80E40000, 0xA0000000,
	0xA0550000, 0x02000001, 0x800F0001, 0xA0AA0000, 0x02000001, 0x80010001, 0x80000000, 0x03000042,
	0x800F0001, 0x80E40001, 0xA0E40801, 0x02000001, 0x800F0002, 0xA0AA0000, 0x02000001, 0x80010002,
	0x80550000, 0x03000042, 0x800F0002, 0x80E40002, 0xA0E40801, 0x02000001, 0x800F0003, 0xA0AA0000,
	0x02000001, 0x80010003, 0x80AA0000, 0x03000042, 0x800F0003, 0x80E40003, 0xA0E40801, 0x02000001,
	0x80010800, 0x80000001, 0x02000001, 0x80020800, 0x80550002, 0x02000001, 0x80040800, 0x80AA0003,
	0x02000001, 0x80080800, 0xA0FF0000, 0x0000FFFF,
};

static struct
{
	GfxVkShader *vertex, *plain, *ramp;
	const GfxVkBlendState *blend;
	const GfxVkDepthStencilState *depthStencil;
	const GfxVkRasterizerState *rasterizer;
	const GfxVkVertexLayout *layout;
	VkSampler nearest, linear;
} s_objects;

GfxVkShader *GfxVkShader_FromSm3(const u32 *tokens, u32 tokenCount)
{
	GfxVkSm3Options options = {};
	GfxVkSm3Shader converted;
	if (!GfxVkSm3_Convert(tokens, tokenCount, &options, &converted))
	{
		GfxVk_SetError(converted.error, 0);
		return nullptr;
	}
	GfxVkShader *shader = GfxVkShader_CreateSm3(&converted);
	GfxVkSm3_Free(&converted);
	return shader;
}

static VkSampler MakeSampler(VkFilter filter)
{
	VkSamplerCreateInfo info = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
	info.magFilter = info.minFilter = filter;
	info.addressModeU = info.addressModeV = info.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
	return GfxVkSampler_Create(&info);
}

static bool MakeObjects()
{
	if (s_objects.linear)
		return true;
	s_objects.vertex = GfxVkShader_FromSm3(s_vertexTokens, sizeof(s_vertexTokens) / 4);
	s_objects.plain = GfxVkShader_FromSm3(s_plainTokens, sizeof(s_plainTokens) / 4);
	s_objects.ramp = GfxVkShader_FromSm3(s_rampTokens, sizeof(s_rampTokens) / 4);
	static GfxVkBlendState blend;
	blend.targets[0].colorWriteMask = 0xF;
	static const GfxVkDepthStencilState depthStencil = {};
	static const GfxVkRasterizerState rasterizer = {0, VK_POLYGON_MODE_FILL, VK_CULL_MODE_NONE, false, true, 0, 0, 0};
	static GfxVkVertexLayout layout;
	layout.attributeCount = 2;
	layout.attributes[0] = {GfxVkSm3_AttributeLocation(0, 0), 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0};  // POSITION
	layout.attributes[1] = {GfxVkSm3_AttributeLocation(5, 0), 0, VK_FORMAT_R32G32_SFLOAT, 16};       // TEXCOORD
	layout.streamCount = 1;
	s_objects.blend = GfxVkBlendState_Create(&blend);
	s_objects.depthStencil = GfxVkDepthStencilState_Create(&depthStencil);
	s_objects.rasterizer = GfxVkRasterizerState_Create(&rasterizer);
	s_objects.layout = GfxVkVertexLayout_Create(&layout);
	s_objects.nearest = MakeSampler(VK_FILTER_NEAREST);
	s_objects.linear = MakeSampler(VK_FILTER_LINEAR);
	return s_objects.vertex && s_objects.plain && s_objects.ramp && s_objects.blend && s_objects.depthStencil
		&& s_objects.rasterizer && s_objects.layout && s_objects.nearest && s_objects.linear;
}

bool GfxVkCopy_Draw(VkCommandBuffer cmd, const GfxVkCopy *copy)
{
	if (!MakeObjects())
		return false;
	const float width = (float)copy->from->extent.width, height = (float)copy->from->extent.height;
	const float left = (float)copy->fromRect.offset.x / width, top = (float)copy->fromRect.offset.y / height;
	const float right = left + (float)copy->fromRect.extent.width / width;
	const float bottom = top + (float)copy->fromRect.extent.height / height;
	const float vertices[4][6] = {
		{-1, 1, 0, 1, left, top}, {1, 1, 0, 1, right, top}, {-1, -1, 0, 1, left, bottom}, {1, -1, 0, 1, right, bottom}};
	GfxVkUpload upload;
	if (!GfxVkUpload_Alloc(sizeof(vertices), 16, &upload))
		return false;
	memcpy(upload.data, vertices, sizeof(vertices));

	static GfxDevice device;  // the render thread's, as every copy is; a kilobyte-sized object better not on its stack
	device.Begin(cmd);
	device.SetRenderTargets(1, &copy->to, nullptr);
	const int rect[4] = {copy->toRect.offset.x, copy->toRect.offset.y, (int)copy->toRect.extent.width,
		(int)copy->toRect.extent.height};
	device.SetViewport(rect, 0.0f, 1.0f);
	device.SetScissor(rect);
	device.SetRenderStates(s_objects.blend, s_objects.depthStencil, s_objects.rasterizer, 0);
	device.SetVertexLayout(s_objects.layout);
	device.SetTopology(VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP);
	device.SetVertexBuffer(0, upload.buffer, upload.offset, sizeof(vertices[0]));
	device.SetShader(GFXVK_VS, s_objects.vertex);
	device.SetShader(GFXVK_PS, copy->ramp ? s_objects.ramp : s_objects.plain);
	device.SetTexture(GFXVK_PS, 0, copy->from, copy->from->textureView);
	device.SetSampler(GFXVK_PS, 0, copy->linear ? s_objects.linear : s_objects.nearest);
	device.SetTexture(GFXVK_PS, 1, copy->ramp, copy->ramp ? copy->ramp->view : VK_NULL_HANDLE);
	device.SetSampler(GFXVK_PS, 1, s_objects.nearest);
	const bool drawn = device.Draw(4, 1, 0, 0);
	device.End();
	return drawn;
}

void GfxVkCopy_Shutdown()
{
	GfxVkShader *const shaders[] = {s_objects.vertex, s_objects.plain, s_objects.ramp};
	for (GfxVkShader *shader : shaders)
		if (shader)
			GfxVkShader_Destroy(shader);
	const VkSampler samplers[] = {s_objects.nearest, s_objects.linear};
	for (VkSampler sampler : samplers)
		if (sampler)
			vk.DestroySampler(gfxVk.device, sampler, nullptr);
	GfxVkPlatform_Free((void *)s_objects.blend);
	GfxVkPlatform_Free((void *)s_objects.depthStencil);
	GfxVkPlatform_Free((void *)s_objects.rasterizer);
	GfxVkPlatform_Free((void *)s_objects.layout);
	memset(&s_objects, 0, sizeof(s_objects));
}
