// Run the real shader creation and device binding code against a recording
// Vulkan dispatch table. No driver required. See tests/speedups/run.py.
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include "gfx_device.h"
#include "gfx_wide.h"
#include "vk_platform.h"
#include "enhanced/cpu.h"

VkApi vk = {};
GfxVkContext gfxVk = {};
static u32 updates, binds, transitions, expectedOffset;
static GfxVkImage sampled, storage;
static GfxVkWide wide;
static const GfxVkShaderBinding layout[] = {
	{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC},
	{1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER},
	{15, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC},
	{16, VK_DESCRIPTOR_TYPE_SAMPLER},
	{32, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_IMAGE_VIEW_TYPE_2D},
	{96, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_IMAGE_VIEW_TYPE_2D},
};

void *GfxVkPlatform_Alloc(u64 bytes) { return calloc(1, bytes); }
void GfxVk_SetError(const char *, int) { abort(); }
void GfxVkOcclusion_EndSegment(VkCommandBuffer) { abort(); }
void GfxVkImage_Transition(VkCommandBuffer, GfxVkImage *image, VkImageLayout target)
{
	assert((image == &sampled && target == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)
	    || (image == &storage && target == VK_IMAGE_LAYOUT_GENERAL));
	image->layout = target;
	++transitions;
}

static void Capture(VkDevice, u32 n, const VkWriteDescriptorSet *writes, u32, const VkCopyDescriptorSet *)
{
	assert(n == 6);
	for (u32 i = 0; i < n; ++i)
	{
		const VkWriteDescriptorSet &w = writes[i];
		assert(w.sType == VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET && !w.pNext && !w.pTexelBufferView);
		assert(w.dstBinding == layout[i].binding && w.dstArrayElement == 0 && w.descriptorCount == 1);
		assert(w.descriptorType == layout[i].type && w.dstSet == (VkDescriptorSet)3);
		if (i < 3)
		{
			assert(w.pBufferInfo->buffer == (VkBuffer)4 && w.pBufferInfo->range == 256);
			assert(w.pBufferInfo->offset == (i == 1 ? (updates ? 1024u : 512u) : 0u));
		}
		else if (i == 3)
			assert(w.pImageInfo->sampler == (VkSampler)5);
		else if (i == 4)
			assert(w.pImageInfo->imageView == sampled.srgbTextureView && w.pImageInfo->imageLayout == sampled.layout);
		else
			assert(w.pImageInfo->imageView == storage.view && w.pImageInfo->imageLayout == storage.layout);
	}
	++updates;
}

int main()
{
	if (!Enhanced_CpuHasAVX2())
		return 1;
	vk.CreateShaderModule = [](VkDevice, const VkShaderModuleCreateInfo *, const VkAllocationCallbacks *, VkShaderModule *out) {
		*out = (VkShaderModule)1;
		return VK_SUCCESS;
	};
	vk.CreateDescriptorSetLayout = [](VkDevice, const VkDescriptorSetLayoutCreateInfo *info,
	                                  const VkAllocationCallbacks *, VkDescriptorSetLayout *out) {
		assert(info->bindingCount == 6);
		*out = (VkDescriptorSetLayout)2;
		return VK_SUCCESS;
	};
	vk.AllocateDescriptorSets = [](VkDevice, const VkDescriptorSetAllocateInfo *, VkDescriptorSet *out) {
		*out = (VkDescriptorSet)3;
		return VK_SUCCESS;
	};
	vk.UpdateDescriptorSets = Capture;
	vk.CmdBindDescriptorSets = [](VkCommandBuffer, VkPipelineBindPoint point, VkPipelineLayout, u32 first, u32 count,
	                              const VkDescriptorSet *sets, u32 n, const u32 *offsets) {
		assert(point == VK_PIPELINE_BIND_POINT_GRAPHICS && first == GFXVK_PS && count == 1);
		assert(*sets == (VkDescriptorSet)3 && n == 2 && offsets[0] == expectedOffset && offsets[1] == 768);
		++binds;
	};

	GfxDevice device = {};
	GfxVkShader *shader = GfxVkShader_Create(GFXVK_PS, nullptr, 0, layout, 6, 0);
	assert(shader);
	device.SetShader(GFXVK_PS, shader);
	device.SetConstants(GFXVK_PS, 0, (VkBuffer)4, 0, 256);
	device.SetConstants(GFXVK_PS, 1, (VkBuffer)4, 512, 256);
	device.SetConstants(GFXVK_PS, 15, (VkBuffer)4, 768, 256);
	device.SetSampler(GFXVK_PS, 0, (VkSampler)5);
	sampled.srgbTextureView = (VkImageView)6;
	sampled.wide = &wide;
	storage.view = (VkImageView)7;
	device.SetTexture(GFXVK_PS, 0, &sampled, sampled.srgbTextureView);
	device.bindings[GFXVK_PS].unordered[0].image = &storage;
	bool linear = false;
	assert(device.WideReads(&linear) && linear);
	assert(device.PrepareImages(GFXVK_PS, 1) && transitions == 2);
	assert(device.PrepareImages(GFXVK_PS, 1) && transitions == 2);
	auto bind = [&] { assert(device.BindDescriptors(GFXVK_PS, 1, VK_PIPELINE_BIND_POINT_GRAPHICS, VK_NULL_HANDLE)); };
	bind();
	bind();
	assert(updates == 1 && binds == 1);
	expectedOffset = 256;
	device.SetConstants(GFXVK_PS, 0, (VkBuffer)4, expectedOffset, 256);
	bind();
	assert(updates == 1 && binds == 2);
	device.SetConstants(GFXVK_PS, 1, (VkBuffer)4, 1024, 256);
	bind();
	assert(updates == 2 && binds == 3);
	free(shader);
	puts("Vulkan descriptor writes, dynamic rebinds, transitions and HDR reads passed");
}
