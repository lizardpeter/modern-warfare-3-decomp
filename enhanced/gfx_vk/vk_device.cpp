// The Vulkan device: start-up, device memory, frames and the swap chain (vk_device.h, docs/vulkan.md).

#include <string.h>

#include "gfx_wide.h"
#include "vk_latency.h"
#include "vk_platform.h"
#include "vk_present.h"

GfxVkContext gfxVk;

// ---- small things ------------------------------------------------------------------------------------------
// The driver allocates memory or waits for the GPU under some of these, so a thread that finds one held sleeps.
static void Lock(GfxVkMutex *lock)
{
	GfxVkPlatform_Lock(lock);
}

static void Unlock(GfxVkMutex *lock)
{
	GfxVkPlatform_Unlock(lock);
}

// Vulkan takes one thread's work for the queue at a time (and waits for the whole device count): the render thread
// submits frames, any thread that loads submits its uploads (engine/vk_resources_engine.cpp).
static GfxVkMutex s_queueLock;

VkResult GfxVk_Submit(const VkSubmitInfo2 *submit, VkFence fence)
{
	Lock(&s_queueLock);
	VkResult result = vk.QueueSubmit2(gfxVk.queue, 1, submit, fence);
	Unlock(&s_queueLock);
	return result;
}

void GfxVk_WaitIdle()
{
	Lock(&s_queueLock);
	vk.DeviceWaitIdle(gfxVk.device);
	Unlock(&s_queueLock);
}

void GfxVk_SetError(const char *what, int result)
{
	char *out = gfxVk.error;
	char *end = gfxVk.error + sizeof(gfxVk.error) - 16;
	while (*what && out < end)
		*out++ = *what++;
	if (result)
	{
		*out++ = ' ';
		*out++ = '(';
		unsigned int value = (unsigned int)(result < 0 ? -result : result);
		if (result < 0)
			*out++ = '-';
		char digits[12];
		int count = 0;
		do
		{
			digits[count++] = (char)('0' + value % 10);
			value /= 10;
		} while (value);
		while (count)
			*out++ = digits[--count];
		*out++ = ')';
	}
	*out = 0;
	GfxVkPlatform_Log(gfxVk.error);
}

static bool Fail(const char *what, int result = 0)
{
	GfxVk_SetError(what, result);
	return false;
}

static bool HasName(const char *name, const VkExtensionProperties *list, u32 count)
{
	for (u32 i = 0; i < count; i++)
		if (!strcmp(list[i].extensionName, name))
			return true;
	return false;
}

// ---- device memory -----------------------------------------------------------------------------------------
// Memory comes from the driver in large blocks, one list of free ranges per block, first fit. An allocation larger
// than a block gets a block of its own. A block whose last allocation is freed goes back to the driver.
struct MemoryRange
{
	VkDeviceSize offset, size;
};

struct MemoryBlock
{
	VkDeviceMemory memory;
	VkDeviceSize size;
	u32 type;
	void *mapped;
	MemoryRange *free;
	u32 freeCount, freeCapacity;
	u32 live;
};

static MemoryBlock s_blocks[GFXVK_MAX_BLOCKS];
static GfxVkMutex s_memoryLock;
static u64 s_bytesInUse, s_bytesReserved;

static VkDeviceSize AlignUp(VkDeviceSize value, VkDeviceSize alignment)
{
	return (value + alignment - 1) / alignment * alignment;
}

static bool AddFree(MemoryBlock *block, VkDeviceSize offset, VkDeviceSize size)
{
	// keep the list sorted by offset and merge with the neighbours
	u32 at = 0;
	while (at < block->freeCount && block->free[at].offset < offset)
		at++;
	if (at > 0 && block->free[at - 1].offset + block->free[at - 1].size == offset)
	{
		block->free[at - 1].size += size;
		if (at < block->freeCount && block->free[at].offset == offset + size)
		{
			block->free[at - 1].size += block->free[at].size;
			memmove(&block->free[at], &block->free[at + 1], (block->freeCount - at - 1) * sizeof(MemoryRange));
			block->freeCount--;
		}
		return true;
	}
	if (at < block->freeCount && block->free[at].offset == offset + size)
	{
		block->free[at].offset = offset;
		block->free[at].size += size;
		return true;
	}
	if (block->freeCount == block->freeCapacity)
	{
		u32 capacity = block->freeCapacity ? block->freeCapacity * 2 : 16;
		MemoryRange *grown = (MemoryRange *)GfxVkPlatform_Realloc(block->free, capacity * sizeof(MemoryRange));
		if (!grown)
			return false;
		block->free = grown;
		block->freeCapacity = capacity;
	}
	memmove(&block->free[at + 1], &block->free[at], (block->freeCount - at) * sizeof(MemoryRange));
	block->free[at].offset = offset;
	block->free[at].size = size;
	block->freeCount++;
	return true;
}

static bool TakeFromBlock(MemoryBlock *block, u32 index, VkDeviceSize size, VkDeviceSize alignment,
	GfxVkAllocation *out)
{
	for (u32 i = 0; i < block->freeCount; i++)
	{
		MemoryRange range = block->free[i];
		VkDeviceSize start = AlignUp(range.offset, alignment);
		if (start + size > range.offset + range.size)
			continue;
		// the range becomes what is left before and after
		memmove(&block->free[i], &block->free[i + 1], (block->freeCount - i - 1) * sizeof(MemoryRange));
		block->freeCount--;
		if (start > range.offset && !AddFree(block, range.offset, start - range.offset))
			return false;
		VkDeviceSize end = start + size;
		if (end < range.offset + range.size && !AddFree(block, end, range.offset + range.size - end))
			return false;
		block->live++;
		out->memory = block->memory;
		out->offset = start;
		out->size = size;
		out->mapped = block->mapped ? (char *)block->mapped + start : nullptr;
		out->block = index + 1;
		s_bytesInUse += size;
		return true;
	}
	return false;
}

static bool MemoryAllocLocked(const VkMemoryRequirements *requirements, VkMemoryPropertyFlags properties,
	GfxVkAllocation *out)
{
	u32 type = VK_MAX_MEMORY_TYPES;
	for (u32 i = 0; i < gfxVk.memory.memoryTypeCount; i++)
	{
		if ((requirements->memoryTypeBits >> i & 1)
			&& (gfxVk.memory.memoryTypes[i].propertyFlags & properties) == properties)
		{
			type = i;
			break;
		}
	}
	if (type == VK_MAX_MEMORY_TYPES)
		return Fail("no memory type for an allocation");
	// buffers and images share blocks, so everything keeps the granularity the device asks between the two
	VkDeviceSize alignment = requirements->alignment;
	if (alignment < gfxVk.properties.limits.bufferImageGranularity)
		alignment = gfxVk.properties.limits.bufferImageGranularity;
	VkDeviceSize size = AlignUp(requirements->size, alignment);
	u32 empty = GFXVK_MAX_BLOCKS;
	for (u32 i = 0; i < GFXVK_MAX_BLOCKS; i++)
	{
		MemoryBlock *block = &s_blocks[i];
		if (!block->memory)
		{
			if (empty == GFXVK_MAX_BLOCKS)
				empty = i;
			continue;
		}
		if (block->type == type && TakeFromBlock(block, i, size, alignment, out))
			return true;
	}
	if (empty == GFXVK_MAX_BLOCKS)
		return Fail("out of device memory blocks");
	MemoryBlock *block = &s_blocks[empty];
	VkMemoryAllocateInfo info = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
	info.allocationSize = size > GFXVK_MEMORY_BLOCK ? size : (VkDeviceSize)GFXVK_MEMORY_BLOCK;
	info.memoryTypeIndex = type;
	VkResult result = vk.AllocateMemory(gfxVk.device, &info, nullptr, &block->memory);
	if (result != VK_SUCCESS)
		return Fail("vkAllocateMemory", result);
	block->size = info.allocationSize;
	block->type = type;
	block->mapped = nullptr;
	block->freeCount = 0;
	block->live = 0;
	if (gfxVk.memory.memoryTypes[type].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)
	{
		result = vk.MapMemory(gfxVk.device, block->memory, 0, VK_WHOLE_SIZE, 0, &block->mapped);
		if (result != VK_SUCCESS)
		{
			vk.FreeMemory(gfxVk.device, block->memory, nullptr);
			block->memory = VK_NULL_HANDLE;
			return Fail("vkMapMemory", result);
		}
	}
	s_bytesReserved += block->size;
	if (!AddFree(block, 0, block->size) || !TakeFromBlock(block, empty, size, alignment, out))
		return Fail("device memory bookkeeping");
	return true;
}

bool GfxVkMemory_Alloc(const VkMemoryRequirements *requirements, VkMemoryPropertyFlags properties,
	GfxVkAllocation *out)
{
	Lock(&s_memoryLock);
	bool ok = MemoryAllocLocked(requirements, properties, out);
	Unlock(&s_memoryLock);
	return ok;
}

void GfxVkMemory_Free(GfxVkAllocation *allocation)
{
	if (!allocation->block)
		return;
	Lock(&s_memoryLock);
	MemoryBlock *block = &s_blocks[allocation->block - 1];
	AddFree(block, allocation->offset, allocation->size);
	s_bytesInUse -= allocation->size;
	if (--block->live == 0)
	{
		vk.FreeMemory(gfxVk.device, block->memory, nullptr);  // unmaps it too
		s_bytesReserved -= block->size;
		GfxVkPlatform_Free(block->free);
		memset(block, 0, sizeof(*block));
	}
	Unlock(&s_memoryLock);
	memset(allocation, 0, sizeof(*allocation));
}

u64 GfxVkMemory_BytesInUse()
{
	return s_bytesInUse;
}

u64 GfxVkMemory_BytesReserved()
{
	return s_bytesReserved;
}

// ---- retiring resources ------------------------------------------------------------------------------------
// A buffer or image the engine frees may still be read by commands already recorded or queued. It is put on the
// recording frame's list and destroyed when that frame slot comes round again, after its fence.
static GfxVkMutex s_retireLock;

static void Retire(const GfxVkRetired *item)
{
	Lock(&s_retireLock);
	GfxVkFrame *frame = &gfxVk.frames[gfxVk.frame];
	if (frame->retiredCount == frame->retiredCapacity)
	{
		u32 capacity = frame->retiredCapacity ? frame->retiredCapacity * 2 : 64;
		GfxVkRetired *grown = (GfxVkRetired *)GfxVkPlatform_Realloc(frame->retired, capacity * sizeof(GfxVkRetired));
		if (!grown)
		{
			Unlock(&s_retireLock);
			Fail("out of memory retiring a resource");
			return;  // leaked rather than destroyed under the GPU
		}
		frame->retired = grown;
		frame->retiredCapacity = capacity;
	}
	frame->retired[frame->retiredCount++] = *item;
	Unlock(&s_retireLock);
}

static void DestroyRetired(GfxVkRetired *retired, u32 count)
{
	for (u32 i = 0; i < count; i++)
	{
		GfxVkRetired *item = &retired[i];
		if (item->view)
			vk.DestroyImageView(gfxVk.device, item->view, nullptr);
		if (item->srgbTextureView)
			vk.DestroyImageView(gfxVk.device, item->srgbTextureView, nullptr);
		if (item->textureView)
			vk.DestroyImageView(gfxVk.device, item->textureView, nullptr);
		if (item->srgbTargetView)
			vk.DestroyImageView(gfxVk.device, item->srgbTargetView, nullptr);
		if (item->buffer)
			vk.DestroyBuffer(gfxVk.device, item->buffer, nullptr);
		if (item->image)
			vk.DestroyImage(gfxVk.device, item->image, nullptr);
		GfxVkMemory_Free(&item->allocation);
	}
}

void GfxVkBuffer_Destroy(GfxVkBuffer *buffer)
{
	if (!buffer->buffer)
		return;
	GfxVkRetired item = {};
	item.buffer = buffer->buffer;
	item.allocation = buffer->allocation;
	Retire(&item);
	memset(buffer, 0, sizeof(*buffer));
}

void GfxVkImage_Destroy(GfxVkImage *image)
{
	if (!image->image)
		return;
	GfxVkWide_Detach(image);
	GfxVkRetired item = {};
	item.view = image->view;
	if (image->textureView != image->view)
		item.textureView = image->textureView;
	item.srgbTextureView = image->srgbTextureView;
	item.srgbTargetView = image->srgbTargetView;
	if (image->ownsImage)
	{
		item.image = image->image;
		item.allocation = image->allocation;
	}
	Retire(&item);
	memset(image, 0, sizeof(*image));
}

// ---- the upload ring ---------------------------------------------------------------------------------------
bool GfxVkUpload_Alloc(VkDeviceSize size, VkDeviceSize alignment, GfxVkUpload *out)
{
	GfxVkFrame *frame = &gfxVk.frames[gfxVk.frame];
	VkDeviceSize start = AlignUp(frame->uploadUsed, alignment ? alignment : 1);
	if (start + size > frame->upload.size)
		return Fail("the frame's upload ring is full");
	frame->uploadUsed = start + size;
	out->buffer = frame->upload.buffer;
	out->offset = start;
	out->data = (char *)frame->upload.allocation.mapped + start;
	return true;
}

// ---- start-up ----------------------------------------------------------------------------------------------
static bool CreateInstance(const GfxVkInitParms *parms, const char *surfaceExtension)
{
	const char *missing = GfxVk_LoadGlobalFunctions();
	if (missing)
		return Fail(missing);
	const char *extensions[2 + GFXVK_PRESENT_EXTENSIONS];
	u32 extensionCount = 0;
	if (surfaceExtension)
	{
		extensions[extensionCount++] = "VK_KHR_surface";
		extensions[extensionCount++] = surfaceExtension;
		extensionCount += GfxVkPresent_InstanceExtensions(extensions + extensionCount);
	}
	const char *layers[1];
	u32 layerCount = 0;
	if (parms->validation)
	{
		VkLayerProperties available[64];
		u32 count = 64;
		vk.EnumerateInstanceLayerProperties(&count, available);
		for (u32 i = 0; i < count; i++)
			if (!strcmp(available[i].layerName, "VK_LAYER_KHRONOS_validation"))
				layers[layerCount++] = "VK_LAYER_KHRONOS_validation";
	}
	VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
	app.pApplicationName = "Call of Duty: Modern Warfare 3";
	app.pEngineName = "iw5";
	app.apiVersion = VK_API_VERSION_1_3;
	VkInstanceCreateInfo info = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
	info.pApplicationInfo = &app;
	info.enabledExtensionCount = extensionCount;
	info.ppEnabledExtensionNames = extensions;
	info.enabledLayerCount = layerCount;
	info.ppEnabledLayerNames = layers;
	VkResult result = vk.CreateInstance(&info, nullptr, &gfxVk.instance);
	if (result != VK_SUCCESS)
		return Fail("vkCreateInstance", result);
	missing = GfxVk_LoadInstanceFunctions(gfxVk.instance, surfaceExtension != nullptr);
	return missing ? Fail(missing) : true;
}

// The first queue family that draws and computes and, with a surface, presents to it.
static bool FindQueueFamily(VkPhysicalDevice gpu, VkSurfaceKHR surface, u32 *family)
{
	VkQueueFamilyProperties families[32];
	u32 count = 32;
	vk.GetPhysicalDeviceQueueFamilyProperties(gpu, &count, families);
	for (u32 i = 0; i < count; i++)
	{
		const VkQueueFlags wanted = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
		if ((families[i].queueFlags & wanted) != wanted)
			continue;
		if (surface)
		{
			VkBool32 presents = VK_FALSE;
			vk.GetPhysicalDeviceSurfaceSupportKHR(gpu, i, surface, &presents);
			if (!presents)
				continue;
		}
		*family = i;
		return true;
	}
	return false;
}

// A discrete GPU before an integrated one before anything else; each must be Vulkan 1.3 with a usable queue.
static bool PickGpu(VkSurfaceKHR surface)
{
	VkPhysicalDevice gpus[16];
	u32 count = 16;
	vk.EnumeratePhysicalDevices(gfxVk.instance, &count, gpus);
	int best = -1;
	for (u32 i = 0; i < count; i++)
	{
		VkPhysicalDeviceProperties properties;
		vk.GetPhysicalDeviceProperties(gpus[i], &properties);
		u32 family;
		if (properties.apiVersion < VK_API_VERSION_1_3 || !FindQueueFamily(gpus[i], surface, &family))
			continue;
		int score = properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3
			: properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
		if (score > best)
		{
			best = score;
			gfxVk.gpu = gpus[i];
			gfxVk.properties = properties;
			gfxVk.queueFamily = family;
		}
	}
	return best >= 0 ? true : Fail("no Vulkan 1.3 GPU that can draw to the window");
}

static bool CreateDevice(bool withSwapChain)
{
	VkExtensionProperties available[512];
	u32 availableCount = 512;
	vk.EnumerateDeviceExtensionProperties(gfxVk.gpu, nullptr, &availableCount, available);
	const char *extensions[16];
	u32 extensionCount = 0;
	if (withSwapChain)
	{
		if (!HasName("VK_KHR_swapchain", available, availableCount))
			return Fail("the GPU has no VK_KHR_swapchain");
		extensions[extensionCount++] = "VK_KHR_swapchain";
		extensionCount += GfxVkPresent_DeviceExtensions(available, availableCount, extensions + extensionCount);
	}
	gfxVk.memoryBudget = HasName("VK_EXT_memory_budget", available, availableCount);
	if (gfxVk.memoryBudget)
		extensions[extensionCount++] = "VK_EXT_memory_budget";

	VkPhysicalDeviceVulkan12Features has12 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
	VkPhysicalDeviceVulkan13Features has13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
	has13.pNext = &has12;
	VkPhysicalDeviceNonSeamlessCubeMapFeaturesEXT cubes = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_NON_SEAMLESS_CUBE_MAP_FEATURES_EXT};
	const bool cubesKnown = HasName(VK_EXT_NON_SEAMLESS_CUBE_MAP_EXTENSION_NAME, available, availableCount);
	if (cubesKnown)
		has12.pNext = &cubes;
	VkPhysicalDeviceFeatures2 has = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
	has.pNext = &has13;
	vk.GetPhysicalDeviceFeatures2(gfxVk.gpu, &has);
	// all four are required of a Vulkan 1.3 driver; demotion is Direct3D's texkill (sm3_spirv.cpp)
	// Vertices keep small vectors as four bytes read as 0 to 255 (D3DDECLTYPE_UBYTE4)
	VkFormatProperties bytes;
	vk.GetPhysicalDeviceFormatProperties(gfxVk.gpu, VK_FORMAT_R8G8B8A8_USCALED, &bytes);
	if (!(bytes.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT))
		return Fail("the GPU doesn't read four-byte vertex elements as floats");
	if (!has13.dynamicRendering || !has13.synchronization2 || !has13.shaderDemoteToHelperInvocation
		|| !has12.timelineSemaphore)
		return Fail("the GPU lacks dynamic rendering, synchronization2, demotion to helper invocations or timeline semaphores");
	VkPhysicalDeviceVulkan12Properties properties12 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_PROPERTIES};
	VkPhysicalDeviceProperties2 properties = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
	properties.pNext = &properties12;
	vk.GetPhysicalDeviceProperties2(gfxVk.gpu, &properties);
	gfxVk.preserveInfNan = properties12.shaderSignedZeroInfNanPreserveFloat32;
	gfxVk.flushDenormals = properties12.shaderDenormFlushToZeroFloat32;

	// What the game's shaders and passes use (analysis/<build>/renderer): each is enabled where the GPU has it.
	// Tessellation and geometry shaders, compute with storage images and buffers, independent and dual-source blend.
	VkPhysicalDeviceFeatures *e = &gfxVk.enabled;
	const VkPhysicalDeviceFeatures *h = &has.features;
	e->geometryShader = h->geometryShader;
	e->tessellationShader = h->tessellationShader;
	e->samplerAnisotropy = h->samplerAnisotropy;
	e->textureCompressionBC = h->textureCompressionBC;
	e->independentBlend = h->independentBlend;
	e->dualSrcBlend = h->dualSrcBlend;
	e->depthClamp = h->depthClamp;
	e->depthBiasClamp = h->depthBiasClamp;
	e->fillModeNonSolid = h->fillModeNonSolid;
	e->imageCubeArray = h->imageCubeArray;
	e->multiDrawIndirect = h->multiDrawIndirect;
	e->drawIndirectFirstInstance = h->drawIndirectFirstInstance;
	e->fragmentStoresAndAtomics = h->fragmentStoresAndAtomics;
	e->vertexPipelineStoresAndAtomics = h->vertexPipelineStoresAndAtomics;
	e->shaderStorageImageExtendedFormats = h->shaderStorageImageExtendedFormats;
	e->shaderImageGatherExtended = h->shaderImageGatherExtended;
	e->shaderClipDistance = h->shaderClipDistance;
	e->shaderCullDistance = h->shaderCullDistance;
	e->sampleRateShading = h->sampleRateShading;
	e->occlusionQueryPrecise = h->occlusionQueryPrecise;
	e->largePoints = h->largePoints;  // Direct3D 9's point sizes
	e->shaderTessellationAndGeometryPointSize = h->shaderTessellationAndGeometryPointSize;

	VkPhysicalDeviceVulkan12Features want12 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
	want12.timelineSemaphore = VK_TRUE;
	VkPhysicalDeviceVulkan13Features want13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
	want13.pNext = &want12;
	want13.dynamicRendering = VK_TRUE;
	want13.synchronization2 = VK_TRUE;
	want13.shaderDemoteToHelperInvocation = VK_TRUE;
	gfxVk.nonSeamlessCubes = cubesKnown && cubes.nonSeamlessCubeMap;
	if (gfxVk.nonSeamlessCubes)
	{
		extensions[extensionCount++] = VK_EXT_NON_SEAMLESS_CUBE_MAP_EXTENSION_NAME;
		cubes.pNext = nullptr;
		want12.pNext = &cubes;
	}
	VkPhysicalDeviceFeatures2 want = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
	want.pNext = &want13;
	GfxVkLatencyFeatures latencyFeatures;
	if (withSwapChain)  // the low latency modes need the frames they pace to be presented
		want.pNext = GfxVkLatency_Request(available, availableCount, extensions, &extensionCount, &latencyFeatures, want.pNext);
	want.features = gfxVk.enabled;

	float priority = 1.0f;
	VkDeviceQueueCreateInfo queue = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
	queue.queueFamilyIndex = gfxVk.queueFamily;
	queue.queueCount = 1;
	queue.pQueuePriorities = &priority;
	VkDeviceCreateInfo info = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
	info.pNext = &want;
	info.queueCreateInfoCount = 1;
	info.pQueueCreateInfos = &queue;
	info.enabledExtensionCount = extensionCount;
	info.ppEnabledExtensionNames = extensions;
	VkResult result = vk.CreateDevice(gfxVk.gpu, &info, nullptr, &gfxVk.device);
	if (result != VK_SUCCESS)
		return Fail("vkCreateDevice", result);
	const char *missing = GfxVk_LoadDeviceFunctions(gfxVk.device, withSwapChain);
	if (missing)
		return Fail(missing);
	if (withSwapChain)
		GfxVkPresent_LoadFunctions();
	if (withSwapChain && !GfxVkLatency_Create())
		return Fail("vkCreateSemaphore (low latency)");
	vk.GetDeviceQueue(gfxVk.device, gfxVk.queueFamily, 0, &gfxVk.queue);
	vk.GetPhysicalDeviceMemoryProperties(gfxVk.gpu, &gfxVk.memory);
	return true;
}

// A command buffer for the frame to go on in, begun: one it had in an earlier turn, or a new one.
static bool NextCommandBuffer(GfxVkFrame *frame)
{
	if (frame->commandCount == frame->commandCapacity)
	{
		VkCommandBuffer *grown = (VkCommandBuffer *)GfxVkPlatform_Realloc(frame->commands,
			(frame->commandCapacity + 1) * sizeof(VkCommandBuffer));
		if (!grown)
			return Fail("out of memory for command buffers");
		frame->commands = grown;
		VkCommandBufferAllocateInfo alloc = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
		alloc.commandPool = frame->pool;
		alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		alloc.commandBufferCount = 1;
		VkResult result = vk.AllocateCommandBuffers(gfxVk.device, &alloc, &frame->commands[frame->commandCapacity]);
		if (result != VK_SUCCESS)
			return Fail("vkAllocateCommandBuffers", result);
		frame->commandCapacity++;
	}
	frame->cmd = frame->commands[frame->commandCount++];
	VkCommandBufferBeginInfo begin = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
	begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	VkResult result = vk.BeginCommandBuffer(frame->cmd, &begin);
	return result == VK_SUCCESS ? true : Fail("vkBeginCommandBuffer", result);
}

static bool CreateFrames()
{
	VkSemaphoreTypeCreateInfo timeline = {VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
	timeline.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
	VkSemaphoreCreateInfo semaphore = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
	semaphore.pNext = &timeline;
	if (vk.CreateSemaphore(gfxVk.device, &semaphore, nullptr, &gfxVk.timeline) != VK_SUCCESS)
		return Fail("vkCreateSemaphore (timeline)");
	for (u32 i = 0; i < GFXVK_FRAMES; i++)
	{
		GfxVkFrame *frame = &gfxVk.frames[i];
		VkCommandPoolCreateInfo pool = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
		pool.queueFamilyIndex = gfxVk.queueFamily;
		VkResult result = vk.CreateCommandPool(gfxVk.device, &pool, nullptr, &frame->pool);
		if (result != VK_SUCCESS)
			return Fail("vkCreateCommandPool", result);
		VkFenceCreateInfo fence = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
		result = vk.CreateFence(gfxVk.device, &fence, nullptr, &frame->fence);
		if (result != VK_SUCCESS)
			return Fail("vkCreateFence", result);
		const VkDescriptorPoolSize sizes[] = {
			{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 16384}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 16384},
			{VK_DESCRIPTOR_TYPE_SAMPLER, 65536},
			{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 65536}, {VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 8192},
			{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 16384},
		};
		VkDescriptorPoolCreateInfo descriptors = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
		descriptors.maxSets = 16384;
		descriptors.poolSizeCount = sizeof(sizes) / sizeof(sizes[0]);
		descriptors.pPoolSizes = sizes;
		result = vk.CreateDescriptorPool(gfxVk.device, &descriptors, nullptr, &frame->descriptors);
		if (result != VK_SUCCESS)
			return Fail("vkCreateDescriptorPool", result);
		const VkBufferUsageFlags usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT
			| VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
			| VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
		if (!GfxVkBuffer_Create(&frame->upload, GFXVK_UPLOAD_RING, usage, true) || !GfxVkOcclusion_CreatePool(frame))
			return false;
	}
	return true;
}

// ---- the swap chain ----------------------------------------------------------------------------------------
static void DestroySwapChainViews()
{
	for (u32 i = 0; i < gfxVk.swap.imageCount; i++)
	{
		if (gfxVk.swap.images[i].view)
			vk.DestroyImageView(gfxVk.device, gfxVk.swap.images[i].view, nullptr);
		if (gfxVk.swap.rendered[i])
			vk.DestroySemaphore(gfxVk.device, gfxVk.swap.rendered[i], nullptr);
		gfxVk.swap.rendered[i] = VK_NULL_HANDLE;
		memset(&gfxVk.swap.images[i], 0, sizeof(GfxVkImage));
	}
	gfxVk.swap.imageCount = 0;
}

// The game leaves V-Sync off: IMMEDIATE presents the moment the frame is done and may tear, which is the lowest
// latency there is. MAILBOX (no tearing, no waiting) only where IMMEDIATE is missing; FIFO is always there.
static VkPresentModeKHR PickPresentMode(bool vsync)
{
	if (vsync)
		return VK_PRESENT_MODE_FIFO_KHR;
	VkPresentModeKHR modes[16];
	const u32 count = GfxVkPresent_Modes(modes, 16);
	bool mailbox = false;
	for (u32 i = 0; i < count; i++)
	{
		if (modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR)
			return VK_PRESENT_MODE_IMMEDIATE_KHR;
		mailbox |= modes[i] == VK_PRESENT_MODE_MAILBOX_KHR;
	}
	return mailbox ? VK_PRESENT_MODE_MAILBOX_KHR : VK_PRESENT_MODE_FIFO_KHR;
}

static u32 Clamp(u32 value, u32 low, u32 high)
{
	return value < low ? low : value > high ? high : value;
}

// The surface is gone (VK_ERROR_SURFACE_LOST_KHR: a display driver that started again, a session switched): the swap chain
// goes too, and the window gets a new one. False while it can't have one.
static bool RemakeSurface()
{
	GfxVkSwapChain *swap = &gfxVk.swap;
	GfxVk_WaitIdle();
	GfxVkPresent_GiveMonitor();
	GfxVkLatency_SwapChainGone();
	DestroySwapChainViews();
	if (swap->swapchain)
		vk.DestroySwapchainKHR(gfxVk.device, swap->swapchain, nullptr);
	swap->swapchain = VK_NULL_HANDLE;
	if (swap->surface)
		vk.DestroySurfaceKHR(gfxVk.instance, swap->surface, nullptr);
	swap->surface = VK_NULL_HANDLE;
	VkBool32 presents = VK_FALSE;
	if (GfxVkPlatform_CreateSurface(gfxVk.instance, swap->window, &swap->surface) != VK_SUCCESS)
		swap->surface = VK_NULL_HANDLE;
	else
		vk.GetPhysicalDeviceSurfaceSupportKHR(gfxVk.gpu, gfxVk.queueFamily, swap->surface, &presents);
	swap->surfaceLost = !presents;
	return presents;
}

// What a surface that is lost means for a call that found it so: a new one with the next swap chain. Frames aren't shown
// until there is one, and the game goes on.
static bool SurfaceLost(VkResult result)
{
	if (result != VK_ERROR_SURFACE_LOST_KHR)
		return false;
	if (!gfxVk.swap.surfaceLost)
		GfxVkPlatform_Log("the window's surface was lost: making another");
	gfxVk.swap.surfaceLost = gfxVk.swap.stale = true;
	return true;
}

// Makes the swap chain for the surface as it is now. While the window has no area there can be none: it stays stale.
static bool RemakeSwapChain()
{
	GfxVkSwapChain *swap = &gfxVk.swap;
	swap->stale = true;
	if (swap->surfaceLost && !RemakeSurface())
		return true;
	VkSurfaceCapabilitiesKHR caps;
	VkResult result = GfxVkPresent_Capabilities(&caps);
	if (SurfaceLost(result))
		return true;
	if (result != VK_SUCCESS)
		return Fail("vkGetPhysicalDeviceSurfaceCapabilitiesKHR", result);
	VkExtent2D extent = caps.currentExtent;
	if (extent.width == 0xFFFFFFFF)
	{
		extent.width = Clamp(swap->width, caps.minImageExtent.width, caps.maxImageExtent.width);
		extent.height = Clamp(swap->height, caps.minImageExtent.height, caps.maxImageExtent.height);
	}
	if (!extent.width || !extent.height || !caps.maxImageExtent.width || !caps.maxImageExtent.height)
		return true;
	GfxVk_WaitIdle();
	GfxVkPresent_GiveMonitor();
	VkSurfaceFormatKHR formats[64];
	u32 formatCount = 64;
	result = vk.GetPhysicalDeviceSurfaceFormatsKHR(gfxVk.gpu, swap->surface, &formatCount, formats);
	if (SurfaceLost(result))
		return true;
	if (!GfxVkPresent_PickFormat(formats, formatCount, &swap->format))
		return Fail("the window's surface has no format that shows colours as they are");
	swap->presentMode = PickPresentMode(swap->vsync);
	swap->extent = extent;
	u32 imageCount = caps.minImageCount + 1;
	if (caps.maxImageCount && imageCount > caps.maxImageCount)
		imageCount = caps.maxImageCount;
	if (imageCount > GFXVK_MAX_SWAP_IMAGES)
		imageCount = GFXVK_MAX_SWAP_IMAGES;

	VkSwapchainCreateInfoKHR info = {VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
	info.surface = swap->surface;
	info.minImageCount = imageCount;
	info.imageFormat = swap->format.format;
	info.imageColorSpace = swap->format.colorSpace;
	info.imageExtent = swap->extent;
	info.imageArrayLayers = 1;
	// every surface's images can be drawn to; most can be copied to as well
	info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | (caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT);
	info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
	info.preTransform = caps.currentTransform;
	info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
	info.presentMode = swap->presentMode;
	info.clipped = VK_TRUE;
	info.oldSwapchain = swap->swapchain;
	// a request for exclusive full screen, and then the low latency's in front of it
	const void *exclusive = GfxVkPresent_SwapChainNext();
	VkSwapchainLatencyCreateInfoNV latencyInfo;
	info.pNext = GfxVkLatency_SwapChainInfo(&latencyInfo, exclusive);
	VkSwapchainKHR created = VK_NULL_HANDLE;
	result = vk.CreateSwapchainKHR(gfxVk.device, &info, nullptr, &created);
	if (exclusive && result != VK_SUCCESS && result != VK_ERROR_SURFACE_LOST_KHR && result != VK_ERROR_DEVICE_LOST)
	{
		// exclusive full screen is refused for this window: one like any other, which the caller sees (MadeExclusive)
		GfxVkPresent_SetExclusive(nullptr);
		info.pNext = GfxVkLatency_SwapChainInfo(&latencyInfo, nullptr);
		info.presentMode = swap->presentMode = PickPresentMode(swap->vsync);
		info.oldSwapchain = VK_NULL_HANDLE;  // retired by the call that failed
		GfxVkLatency_SwapChainGone();
		DestroySwapChainViews();
		if (swap->swapchain)
			vk.DestroySwapchainKHR(gfxVk.device, swap->swapchain, nullptr);
		swap->swapchain = VK_NULL_HANDLE;
		result = vk.CreateSwapchainKHR(gfxVk.device, &info, nullptr, &created);
	}
	if (SurfaceLost(result))
		return true;
	if (result != VK_SUCCESS)
		return Fail("vkCreateSwapchainKHR", result);
	GfxVkLatency_SwapChainGone();
	DestroySwapChainViews();
	if (swap->swapchain)
		vk.DestroySwapchainKHR(gfxVk.device, swap->swapchain, nullptr);
	swap->swapchain = created;
	GfxVkLatency_SwapChainMade();

	VkImage images[GFXVK_MAX_SWAP_IMAGES];
	u32 count = GFXVK_MAX_SWAP_IMAGES;
	result = vk.GetSwapchainImagesKHR(gfxVk.device, swap->swapchain, &count, images);
	if (result != VK_SUCCESS && result != VK_INCOMPLETE)
		return Fail("vkGetSwapchainImagesKHR", result);
	swap->imageCount = count;
	for (u32 i = 0; i < count; i++)
	{
		GfxVkImage *image = &swap->images[i];
		image->image = images[i];
		image->format = swap->format.format;
		image->extent.width = swap->extent.width;
		image->extent.height = swap->extent.height;
		image->extent.depth = 1;
		image->mipLevels = 1;
		image->arrayLayers = 1;
		image->samples = VK_SAMPLE_COUNT_1_BIT;
		image->aspect = VK_IMAGE_ASPECT_COLOR_BIT;
		image->usage = info.imageUsage;
		image->layout = VK_IMAGE_LAYOUT_UNDEFINED;
		image->ownsImage = false;
		image->viewType = VK_IMAGE_VIEW_TYPE_2D;
		image->view = GfxVkImage_CreateView(image, VK_IMAGE_VIEW_TYPE_2D, 0, 1, 0, 1);
		if (!image->view)
			return false;
		VkSemaphoreCreateInfo semaphore = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
		result = vk.CreateSemaphore(gfxVk.device, &semaphore, nullptr, &swap->rendered[i]);
		if (result != VK_SUCCESS)
			return Fail("vkCreateSemaphore", result);
	}
	swap->stale = false;
	GfxVkPresent_Made();
	return true;
}

bool GfxVk_ResizeSwapChain(u32 width, u32 height, bool vsync)
{
	gfxVk.swap.width = width;
	gfxVk.swap.height = height;
	gfxVk.swap.vsync = vsync;
	return RemakeSwapChain();
}

bool GfxVk_AcquireBackBuffer(GfxVkImage **image)
{
	GfxVkFrame *frame = &gfxVk.frames[gfxVk.frame];
	GfxVkSwapChain *swap = &gfxVk.swap;
	*image = nullptr;
	if (!gfxVk.hasSwapChain)
		return true;
	// a window being dragged can change again between the new swap chain and its first image
	for (u32 attempt = 0; attempt < 3 && !frame->presents; attempt++)
	{
		if (swap->stale && GfxVkPresent_MadeExclusive())
			return true;  // the window's thread makes the next one (vk_present.h)
		if (swap->stale && !RemakeSwapChain())
			return false;
		if (swap->stale)
			return true;  // no area, or no surface: nobody would see it
		// at most a second: a driver that holds its images back while the monitor changes hands mustn't stop the game
		const double before = GfxVkLatency_Now();
		VkResult result = vk.AcquireNextImageKHR(gfxVk.device, swap->swapchain, 1000000000ull, swap->acquired[gfxVk.frame],
			VK_NULL_HANDLE, &swap->current);
		gfxVkLatency.waited += GfxVkLatency_Now() - before;
		if (result == VK_TIMEOUT || result == VK_NOT_READY)
			return true;
		if (result == VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT)
			GfxVkPresent_MonitorLost();
		if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT || SurfaceLost(result))
			swap->stale = true;
		else if (result == VK_SUCCESS || result == VK_SUBOPTIMAL_KHR)
			frame->presents = true;
		else
			return Fail("vkAcquireNextImageKHR", result);
	}
	if (!frame->presents)
		return true;
	*image = &swap->images[swap->current];
	return true;
}

static bool CreateSwapChain(const GfxVkInitParms *parms)
{
	for (u32 i = 0; i < GFXVK_FRAMES; i++)
	{
		VkSemaphoreCreateInfo info = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
		if (vk.CreateSemaphore(gfxVk.device, &info, nullptr, &gfxVk.swap.acquired[i]) != VK_SUCCESS)
			return Fail("vkCreateSemaphore");
	}
	gfxVk.hasSwapChain = true;
	return GfxVk_ResizeSwapChain(parms->width, parms->height, parms->vsync);
}

bool GfxVk_DepthFormatSupported(VkFormat format)
{
	const VkFormatFeatureFlags needed = VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT
		| VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
	VkFormatProperties properties;
	vk.GetPhysicalDeviceFormatProperties(gfxVk.gpu, format, &properties);
	return (properties.optimalTilingFeatures & needed) == needed;
}

// ---- the null resources ------------------------------------------------------------------------------------
// Direct3D lets a shader read a slot nothing is bound to, and the game relies on it: a buffer reads zero, a texture
// opaque black in Direct3D 9 (0, 0, 0, 1). Vulkan needs every descriptor a shader can reach to hold something, so
// unbound slots get these.
static bool CreateNullResources()
{
	GfxVkImageParms parms = {};
	parms.format = VK_FORMAT_R8G8B8A8_UNORM;
	parms.width = parms.height = parms.depth = 1;
	parms.mipLevels = parms.arrayLayers = 1;
	parms.samples = VK_SAMPLE_COUNT_1_BIT;
	parms.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	parms.components.a = VK_COMPONENT_SWIZZLE_ONE;
	if (!GfxVkImage_Create(&gfxVk.nullImage, &parms))
		return false;
	// a cube and a volume too: a shader's image is of one kind, and the view bound to it must be of that kind
	parms.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
	parms.arrayLayers = 6;
	parms.cube = true;
	if (!GfxVkImage_Create(&gfxVk.nullCube, &parms))
		return false;
	parms.arrayLayers = 1;
	parms.cube = false;
	parms.volume = true;
	if (!GfxVkImage_Create(&gfxVk.nullVolume, &parms))
		return false;
	parms.volume = false;
	parms.components = {};
	parms.format = VK_FORMAT_D32_SFLOAT;
	if (!GfxVkImage_Create(&gfxVk.nullDepth, &parms))
		return false;
	const VkBufferUsageFlags usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
		| VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
	if (!GfxVkBuffer_Create(&gfxVk.nullBuffer, 65536, usage, true))
		return false;
	memset(gfxVk.nullBuffer.allocation.mapped, 0, 65536);
	VkSamplerCreateInfo sampler = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
	sampler.maxLod = VK_LOD_CLAMP_NONE;
	gfxVk.nullSampler = GfxVkSampler_Create(&sampler);
	VkDescriptorSetLayoutCreateInfo layout = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
	VkResult result = vk.CreateDescriptorSetLayout(gfxVk.device, &layout, nullptr, &gfxVk.emptySetLayout);
	if (result != VK_SUCCESS)
		return Fail("vkCreateDescriptorSetLayout", result);
	// clear the texel in the first frame's commands
	VkCommandBuffer cmd = GfxVk_BeginFrame();
	if (!cmd)
		return false;
	VkClearColorValue zero = {};
	VkImageSubresourceRange range = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, VK_REMAINING_ARRAY_LAYERS};
	GfxVkImage *const images[] = {&gfxVk.nullImage, &gfxVk.nullCube, &gfxVk.nullVolume};
	for (GfxVkImage *image : images)
	{
		GfxVkImage_Transition(cmd, image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
		vk.CmdClearColorImage(cmd, image->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &zero, 1, &range);
		GfxVkImage_Transition(cmd, image, VK_IMAGE_LAYOUT_GENERAL);
	}
	const VkClearDepthStencilValue far = {1.0f, 0};
	const VkImageSubresourceRange depthRange = {VK_IMAGE_ASPECT_DEPTH_BIT, 0, 1, 0, 1};
	GfxVkImage_Transition(cmd, &gfxVk.nullDepth, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
	vk.CmdClearDepthStencilImage(cmd, gfxVk.nullDepth.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &far, 1, &depthRange);
	GfxVkImage_Transition(cmd, &gfxVk.nullDepth, VK_IMAGE_LAYOUT_GENERAL);
	return GfxVk_EndFrame();
}

bool GfxVk_Init(const GfxVkInitParms *parms)
{
	memset(&gfxVk, 0, sizeof(gfxVk));
	const char *surfaceExtension = parms->surfaceExtension;
	if (!surfaceExtension && parms->window)
		surfaceExtension = GfxVkPlatform_SurfaceExtension();
	if (!CreateInstance(parms, surfaceExtension))
		return false;
	gfxVk.swap.window = parms->window;
	if (surfaceExtension)
	{
		VkResult result = GfxVkPlatform_CreateSurface(gfxVk.instance, parms->window, &gfxVk.swap.surface);
		if (result != VK_SUCCESS)
			return Fail("creating the window's surface", result);
	}
	if (!PickGpu(gfxVk.swap.surface) || !CreateDevice(surfaceExtension != nullptr) || !CreateFrames())
		return false;
	gfxVk.frame = GFXVK_FRAMES - 1;  // the first BeginFrame moves to frame 0
	// before the swap chain exists, so the frame that sets them up presents nothing
	if (!CreateNullResources())
		return false;
	return surfaceExtension ? CreateSwapChain(parms) : true;
}

void GfxVk_Shutdown()
{
	// also what a GfxVk_Init that failed half way made: the game tries other settings, on another window, after a failure
	if (gfxVk.device)
	{
		GfxVk_WaitIdle();
		if (gfxVk.shuttingDown)
			gfxVk.shuttingDown();
		GfxVkImage_Destroy(&gfxVk.nullImage);
		GfxVkImage_Destroy(&gfxVk.nullCube);
		GfxVkImage_Destroy(&gfxVk.nullVolume);
		GfxVkImage_Destroy(&gfxVk.nullDepth);
		GfxVkBuffer_Destroy(&gfxVk.nullBuffer);
		if (gfxVk.nullSampler)
			vk.DestroySampler(gfxVk.device, gfxVk.nullSampler, nullptr);
		if (gfxVk.emptySetLayout)
			vk.DestroyDescriptorSetLayout(gfxVk.device, gfxVk.emptySetLayout, nullptr);
		GfxVkOcclusion_Shutdown();
		for (u32 i = 0; i < GFXVK_FRAMES; i++)
			GfxVkBuffer_Destroy(&gfxVk.frames[i].upload);
		for (u32 i = 0; i < GFXVK_FRAMES; i++)
		{
			GfxVkFrame *frame = &gfxVk.frames[i];
			DestroyRetired(frame->retired, frame->retiredCount);
			GfxVkPlatform_Free(frame->retired);
			vk.DestroyDescriptorPool(gfxVk.device, frame->descriptors, nullptr);
			vk.DestroyFence(gfxVk.device, frame->fence, nullptr);
			vk.DestroyCommandPool(gfxVk.device, frame->pool, nullptr);
			GfxVkPlatform_Free(frame->commands);
			vk.DestroySemaphore(gfxVk.device, gfxVk.swap.acquired[i], nullptr);
		}
		vk.DestroySemaphore(gfxVk.device, gfxVk.timeline, nullptr);
		GfxVkLatency_Destroy();
		if (gfxVk.hasSwapChain)
		{
			GfxVkPresent_GiveMonitor();
			DestroySwapChainViews();
			vk.DestroySwapchainKHR(gfxVk.device, gfxVk.swap.swapchain, nullptr);
		}
		vk.DestroyDevice(gfxVk.device, nullptr);
	}
	if (gfxVk.swap.surface)
		vk.DestroySurfaceKHR(gfxVk.instance, gfxVk.swap.surface, nullptr);
	if (gfxVk.instance)
		vk.DestroyInstance(gfxVk.instance, nullptr);
	memset(&gfxVk, 0, sizeof(gfxVk));
}

// ---- frames ------------------------------------------------------------------------------------------------
u64 GfxVk_Position()
{
	return __atomic_load_n(&gfxVk.position, __ATOMIC_ACQUIRE);
}

bool GfxVk_Reached(u64 position)
{
	uint64_t finished = 0;
	if (__atomic_load_n(&gfxVk.lost, __ATOMIC_ACQUIRE))
		return true;  // nobody should wait for a GPU that is gone; the next frame's start reports it
	const VkResult result = vk.GetSemaphoreCounterValue(gfxVk.device, gfxVk.timeline, &finished);
	return result != VK_SUCCESS || finished >= position;
}

bool GfxVk_WaitFor(u64 position)
{
	VkSemaphoreWaitInfo wait = {VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO};
	wait.semaphoreCount = 1;
	wait.pSemaphores = &gfxVk.timeline;
	const uint64_t value = position;
	wait.pValues = &value;
	const VkResult result = vk.WaitSemaphores(gfxVk.device, &wait, ~0ull);
	return result == VK_SUCCESS ? true : Fail("vkWaitSemaphores", result);
}

static bool Lost(const char *what, VkResult result)
{
	__atomic_store_n(&gfxVk.lost, true, __ATOMIC_RELEASE);
	return Fail(what, result);
}

VkCommandBuffer GfxVk_BeginFrame()
{
	const u32 next = (gfxVk.frame + 1) % GFXVK_FRAMES;
	GfxVkFrame *frame = &gfxVk.frames[next];
	if (frame->submitted)
	{
		const double before = GfxVkLatency_Now();
		VkResult result = vk.WaitForFences(gfxVk.device, 1, &frame->fence, VK_TRUE, ~0ull);
		gfxVkLatency.waited += GfxVkLatency_Now() - before;
		if (result != VK_SUCCESS)
		{
			Lost("the GPU stopped working (vkWaitForFences)", result);
			return VK_NULL_HANDLE;
		}
		vk.ResetFences(gfxVk.device, 1, &frame->fence);
		frame->submitted = false;
	}
	// Other threads retire resources at any time. What they retire from here on goes on this frame's list, so the list is
	// emptied in the same step as the frame becomes the one being recorded: nothing put on it now is destroyed below.
	Lock(&s_retireLock);
	gfxVk.frame = next;
	__atomic_store_n(&gfxVk.frameNumber, gfxVk.frameNumber + 1, __ATOMIC_SEQ_CST);
	GfxVkRetired *retired = frame->retired;
	const u32 retiredCount = frame->retiredCount;
	frame->retired = nullptr;
	frame->retiredCount = frame->retiredCapacity = 0;
	Unlock(&s_retireLock);
	DestroyRetired(retired, retiredCount);
	GfxVkPlatform_Free(retired);
	vk.ResetCommandPool(gfxVk.device, frame->pool, 0);
	vk.ResetDescriptorPool(gfxVk.device, frame->descriptors, 0);
	frame->uploadUsed = 0;
	frame->commandCount = 0;
	if (!NextCommandBuffer(frame))
		return VK_NULL_HANDLE;
	__atomic_store_n(&gfxVk.position, gfxVk.position + 1, __ATOMIC_RELEASE);
	gfxVk.recording = true;
	GfxVkOcclusion_BeginFrame(gfxVk.frame, frame->cmd);
	return frame->cmd;
}

// Everything the frame gives the queue goes through here: a part of it (GfxVk_Flush), or the rest.
static bool SubmitFrame(GfxVkFrame *frame, bool last)
{
	VkResult result = vk.EndCommandBuffer(frame->cmd);
	if (result != VK_SUCCESS)
		return Fail("vkEndCommandBuffer", result);
	// another thread may be setting it: for work this frame, which is recorded, can't depend on
	if (void (*submitting)() = __atomic_load_n(&gfxVk.submitting, __ATOMIC_ACQUIRE))
		submitting();
	VkCommandBufferSubmitInfo cmd = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
	cmd.commandBuffer = frame->cmd;
	VkSemaphoreSubmitInfo wait = {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
	wait.semaphore = gfxVk.swap.acquired[gfxVk.frame];
	wait.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	VkSemaphoreSubmitInfo signals[2] = {{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO}, {VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO}};
	signals[0].semaphore = gfxVk.timeline;
	signals[0].value = gfxVk.position;
	signals[0].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	signals[1].semaphore = gfxVk.swap.rendered[gfxVk.swap.current];
	signals[1].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
	const bool presents = last && frame->presents;
	VkSubmitInfo2 submit = {VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
	submit.commandBufferInfoCount = 1;
	submit.pCommandBufferInfos = &cmd;
	submit.waitSemaphoreInfoCount = presents ? 1 : 0;
	submit.pWaitSemaphoreInfos = &wait;
	submit.signalSemaphoreInfoCount = presents ? 2 : 1;
	submit.pSignalSemaphoreInfos = signals;
	VkLatencySubmissionPresentIdNV latencyId;
	GfxVkLatency_BeforeSubmit(&latencyId, &submit);
	result = GfxVk_Submit(&submit, last ? frame->fence : VK_NULL_HANDLE);
	if (result != VK_SUCCESS)
		return Lost("vkQueueSubmit2", result);
	GfxVkLatency_AfterSubmit(gfxVk.position, last);
	return true;
}

VkCommandBuffer GfxVk_Flush()
{
	GfxVkFrame *frame = &gfxVk.frames[gfxVk.frame];
	if (!SubmitFrame(frame, false) || !NextCommandBuffer(frame))
		return VK_NULL_HANDLE;
	__atomic_store_n(&gfxVk.position, gfxVk.position + 1, __ATOMIC_RELEASE);
	return frame->cmd;
}

// Whether the surface has another size than the swap chain. A present may say "suboptimal" for as long as the window is
// on a display it isn't ideal for, which a new swap chain wouldn't change.
static bool SurfaceResized()
{
	VkSurfaceCapabilitiesKHR caps;
	return vk.GetPhysicalDeviceSurfaceCapabilitiesKHR(gfxVk.gpu, gfxVk.swap.surface, &caps) == VK_SUCCESS
		&& caps.currentExtent.width != 0xFFFFFFFF && (caps.currentExtent.width != gfxVk.swap.extent.width
			|| caps.currentExtent.height != gfxVk.swap.extent.height);
}

bool GfxVk_EndFrame()
{
	GfxVkFrame *frame = &gfxVk.frames[gfxVk.frame];
	GfxVkSwapChain *swap = &gfxVk.swap;
	GfxVkOcclusion_EndFrame(gfxVk.frame);
	if (frame->presents)
		GfxVkImage_Transition(frame->cmd, &swap->images[swap->current], VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
	const bool presents = frame->presents;
	const bool submitted = SubmitFrame(frame, true);
	gfxVk.recording = false;
	frame->presents = false;
	frame->submitted = submitted;
	if (!submitted)
		return false;
	if (!presents)
	{
		GfxVkLatency_FrameEnded();
		return true;
	}
	// its contents are not kept: the next frame that gets it starts from nothing
	swap->images[swap->current].layout = VK_IMAGE_LAYOUT_UNDEFINED;
	VkPresentInfoKHR present = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
	present.waitSemaphoreCount = 1;
	present.pWaitSemaphores = &swap->rendered[swap->current];
	present.swapchainCount = 1;
	present.pSwapchains = &swap->swapchain;
	present.pImageIndices = &swap->current;
	GfxVkLatencyPresent latencyId;
	GfxVkLatency_BeforePresent(&latencyId, &present);
	Lock(&s_queueLock);
	const VkResult result = vk.QueuePresentKHR(gfxVk.queue, &present);
	Unlock(&s_queueLock);
	GfxVkLatency_AfterPresent();
	GfxVkLatency_FrameEnded();
	if (result == VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT)
		GfxVkPresent_MonitorLost();
	if (result == VK_ERROR_OUT_OF_DATE_KHR || result == VK_ERROR_FULL_SCREEN_EXCLUSIVE_MODE_LOST_EXT || SurfaceLost(result)
		|| (result == VK_SUBOPTIMAL_KHR && SurfaceResized()))
		swap->stale = true;  // this frame wasn't shown, or not at the window's size; the next one will be
	else if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
		return Lost("vkQueuePresentKHR", result);
	return true;
}
