// gfx_vk/vk_device.h: the Vulkan device under the renderer: instance, device, memory, frames, the swap chain, and the
// objects the engine's resources become. docs/vulkan.md has the design; this is only what the code needs to share.
#pragma once

#include "vk_api.h"

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;

enum
{
	GFXVK_FRAMES = 2,                    // frames the CPU may be ahead of the GPU: one being recorded, one in flight
	GFXVK_MEMORY_BLOCK = 64 << 20,       // device memory is taken from the driver in blocks of this size
	GFXVK_MAX_BLOCKS = 512,
	GFXVK_UPLOAD_RING = 32 << 20,        // per frame: constants and dynamic vertex data
	GFXVK_MAX_COLOR_TARGETS = 8,
	GFXVK_MAX_SWAP_IMAGES = 8,
	GFXVK_OCCLUSION_SEGMENTS = 4096,     // per frame: stretches of drawing counted for occlusion queries (vk_query.cpp)
};

// ---- memory ------------------------------------------------------------------------------------------------
struct GfxVkAllocation
{
	VkDeviceMemory memory;
	VkDeviceSize offset;
	VkDeviceSize size;
	void *mapped;      // for host-visible memory: the address of `offset`
	u32 block;         // index + 1 of the block it was cut from
};

bool GfxVkMemory_Alloc(const VkMemoryRequirements *requirements, VkMemoryPropertyFlags properties,
	GfxVkAllocation *out);
void GfxVkMemory_Free(GfxVkAllocation *allocation);
u64 GfxVkMemory_BytesInUse();
u64 GfxVkMemory_BytesReserved();

// ---- resources ---------------------------------------------------------------------------------------------
struct GfxVkBuffer
{
	VkBuffer buffer;
	VkDeviceSize size;
	VkBufferUsageFlags usage;
	GfxVkAllocation allocation;
};

struct GfxVkImage
{
	VkImage image;
	VkImageView view;              // the whole image, as it is: what a render pass draws to
	VkImageView textureView;       // as shaders sample it (GfxVkImageParms); the same view when nothing sets them apart
	VkImageView srgbTextureView;   // the same, read as sRGB (GfxVkImageParms), or null
	VkImageView srgbTargetView;    // the image as an sRGB colour target (GfxVkImageParms), or null
	VkFormat srgbTargetFormat;
	VkFormat format;
	VkExtent3D extent;
	u32 mipLevels;
	u32 arrayLayers;
	VkSampleCountFlagBits samples;
	VkImageAspectFlags aspect;
	VkImageViewType viewType;      // of the views above: what kind of texture shaders see
	VkImageUsageFlags usage;
	VkImageLayout layout;          // what the whole image is in, as of the commands recorded so far
	GfxVkAllocation allocation;
	bool ownsImage;                // false for swap chain images
	struct GfxVkWide *wide;        // a render target's second image, for HDR (gfx_wide.h), or null
};

struct GfxVkImageParms
{
	VkFormat format;
	u32 width, height, depth;      // depth > 1: a 3D image
	u32 mipLevels, arrayLayers;
	VkSampleCountFlagBits samples;
	VkImageUsageFlags usage;
	bool cube;
	bool volume;                   // a 3D image even of depth 1
	// Shaders read it through these: another format of the same size (sRGB), and which component comes from where.
	VkFormat textureFormat;        // UNDEFINED: format
	VkComponentMapping components;
	// Or, where the reader asks (Direct3D 9's D3DSAMP_SRGBTEXTURE, a sampler's state), as this sRGB format. UNDEFINED: never.
	VkFormat srgbTextureFormat;
	// A colour target drawn to through this sRGB format too, when GfxDevice::SetSrgbWrite asks. UNDEFINED: never.
	VkFormat srgbTargetFormat;
};

// What a shader slot holds: an image, or a range of a buffer (the engine's GfxTexture and GfxBuffer each carry one).
struct GfxVkView
{
	GfxVkImage *image;
	VkImageView imageView;
	GfxVkBuffer *buffer;
	VkDeviceSize offset, range;
};

bool GfxVkBuffer_Create(GfxVkBuffer *buffer, VkDeviceSize size, VkBufferUsageFlags usage, bool hostVisible);
// A buffer the GPU copies into and the CPU reads: in memory the CPU caches where there is some (plain host-visible
// memory of a graphics card is read a hundred times slower than it is written).
bool GfxVkBuffer_CreateReadBack(GfxVkBuffer *buffer, VkDeviceSize size);
void GfxVkBuffer_Destroy(GfxVkBuffer *buffer);       // deferred until the GPU is done with it
bool GfxVkImage_Create(GfxVkImage *image, const GfxVkImageParms *parms);
void GfxVkImage_Destroy(GfxVkImage *image);          // deferred likewise
VkImageView GfxVkImage_CreateView(GfxVkImage *image, VkImageViewType type, u32 firstMip, u32 mipCount,
	u32 firstLayer, u32 layerCount);
void GfxVkImage_Transition(VkCommandBuffer cmd, GfxVkImage *image, VkImageLayout layout);
VkSampler GfxVkSampler_Create(const VkSamplerCreateInfo *info);

// ---- the per-frame upload ring --------------------------------------------------------------------------------
struct GfxVkUpload
{
	VkBuffer buffer;
	VkDeviceSize offset;
	void *data;
};

// Space in the frame being recorded, valid until that frame is recorded again. Fails (false) when the ring is
// full: the caller reports it; nothing wraps into data the GPU may still read.
bool GfxVkUpload_Alloc(VkDeviceSize size, VkDeviceSize alignment, GfxVkUpload *out);

// ---- frames and the device -------------------------------------------------------------------------------------
struct GfxVkRetired
{
	VkBuffer buffer;
	VkImage image;
	VkImageView view, textureView, srgbTextureView, srgbTargetView;
	GfxVkAllocation allocation;
};

struct GfxVkFrame
{
	VkCommandPool pool;
	VkCommandBuffer cmd;           // being recorded: the last of `commands`
	VkCommandBuffer *commands;     // one, and one more for each GfxVk_Flush
	u32 commandCount, commandCapacity;
	VkFence fence;
	VkDescriptorPool descriptors;
	GfxVkBuffer upload;
	VkDeviceSize uploadUsed;
	GfxVkRetired *retired;
	u32 retiredCount, retiredCapacity;
	bool submitted;
	bool presents;                 // it has an image of the swap chain (GfxVk_AcquireBackBuffer) to present
	VkQueryPool occlusion;         // vk_query.cpp
	u32 occlusionUsed;
};

struct GfxVkSwapChain
{
	void *window;                 // the surface is this one's
	VkSurfaceKHR surface;
	bool surfaceLost;             // VK_ERROR_SURFACE_LOST_KHR: the next swap chain gets a new one
	VkSwapchainKHR swapchain;
	VkSurfaceFormatKHR format;
	VkPresentModeKHR presentMode;
	VkExtent2D extent;
	u32 width, height;            // asked for: what the images are where the surface has no size of its own
	bool vsync;
	bool stale;                   // the surface is no longer what the swap chain was made for: made anew before the next
	                              // image, or none while the window has no area (minimised)
	u32 imageCount;
	u32 current;
	GfxVkImage images[GFXVK_MAX_SWAP_IMAGES];
	VkSemaphore acquired[GFXVK_FRAMES];
	// One per swap chain image, not per frame: the presentation engine can hold a present's semaphore until that
	// image is acquired again, which is not when the frame slot comes round.
	VkSemaphore rendered[GFXVK_MAX_SWAP_IMAGES];
};

struct GfxVkInitParms
{
	void *window;                 // null: no surface, no swap chain (the renderer's own tests draw off screen)
	const char *surfaceExtension; // overrides the platform's (tests: VK_EXT_headless_surface), or null
	u32 width, height;
	bool validation;              // ask for the Khronos validation layer when it is installed
	bool vsync;                   // false (the default the game uses): present immediately, tearing allowed
};

struct GfxVkContext
{
	VkInstance instance;
	VkPhysicalDevice gpu;
	VkDevice device;
	VkQueue queue;
	u32 queueFamily;
	VkPhysicalDeviceProperties properties;
	VkPhysicalDeviceMemoryProperties memory;
	VkPhysicalDeviceFeatures enabled;
	bool memoryBudget;            // VK_EXT_memory_budget likewise
	// VK_EXT_non_seamless_cube_map: Direct3D 9 filters each face of a cube map by itself, Vulkan over their edges, which
	// shows as lines where a cube map wasn't made for that (the sky)
	bool nonSeamlessCubes;
	// what a shader may ask of 32-bit floats: infinities and NaN kept (shaderSignedZeroInfNanPreserveFloat32),
	// denormals flushed to zero (shaderDenormFlushToZeroFloat32)
	bool preserveInfNan, flushDenormals;
	GfxVkFrame frames[GFXVK_FRAMES];
	u32 frame;                    // the frame being recorded
	u64 frameNumber;
	VkSemaphore timeline;         // counts the submissions finished
	u64 position;                 // the submission being recorded, or the last one while none is (GfxVk_Position)
	bool recording;               // between BeginFrame and EndFrame
	// HDR (gfx_wide.h): draws write a target's second image too, where it has one; and whether what is drawn is the interface,
	// over a scene that is finished.
	bool wideTargets, wideInterface;
	bool lost;                    // the GPU is gone: nothing submitted will finish any more
	GfxVkSwapChain swap;
	bool hasSwapChain;
	GfxVkImage nullImage;         // what an unbound texture slot reads: one texel of opaque black, Direct3D 9's rule
	                              // (its `view` for storage images: a texel that is all 0)
	GfxVkImage nullCube;          // the same for a cube
	GfxVkImage nullVolume;        // and for a volume
	GfxVkImage nullDepth;         // a depth format, at the far plane: every comparison passes
	GfxVkBuffer nullBuffer;
	VkSampler nullSampler;
	VkDescriptorSetLayout emptySetLayout;
	// Called by GfxVk_EndFrame when the frame is recorded and before it is submitted, for work the frame depends on; and by
	// GfxVk_Shutdown when the GPU has finished, before anything is destroyed. Null: nothing to do.
	void (*submitting)();
	void (*shuttingDown)();
	char error[256];              // why the last call that failed did
};

extern GfxVkContext gfxVk;

bool GfxVk_Init(const GfxVkInitParms *parms);
void GfxVk_Shutdown();
// Starts recording a frame: waits for the GPU to finish the one recorded GFXVK_FRAMES ago, frees what that frame
// retired, and returns the command buffer. Null when the GPU is lost.
VkCommandBuffer GfxVk_BeginFrame();
// The swap chain's next image, for the frame being recorded to draw to: GfxVk_EndFrame then presents it. Asked for as
// late as possible, so that no image is held while the game draws. The swap chain is made anew first when the window
// changed. *image is null, and the frame just isn't shown, without a swap chain or while the window has no area. False:
// it failed for good.
bool GfxVk_AcquireBackBuffer(GfxVkImage **image);
// Submits the frame; presents it if it has an image to present.
bool GfxVk_EndFrame();
// Work for the queue from any thread, in the order of the calls.
VkResult GfxVk_Submit(const VkSubmitInfo2 *submit, VkFence fence);
void GfxVk_WaitIdle();  // until the GPU has finished everything submitted
// Submits what the frame has recorded so far, so that the GPU starts on it and it finishes; the frame goes on in the
// command buffer returned (null when that failed). Not inside a render pass.
VkCommandBuffer GfxVk_Flush();
// Whether the window's swap chain could be made; true too while the window has no area.
bool GfxVk_ResizeSwapChain(u32 width, u32 height, bool vsync);

// A point in the GPU's work: everything recorded or submitted so far is finished when GfxVk_Reached(position) is true.
// Both from any thread. A position in the frame being recorded is only reached after a flush or the frame's end.
u64 GfxVk_Position();
bool GfxVk_Reached(u64 position);
bool GfxVk_WaitFor(u64 position);  // submitted already

// ---- occlusion queries (vk_query.cpp) ---------------------------------------------------------------------------
// Direct3D 9's counts samples from one point in the commands to another, whatever lies between: render passes, copies,
// other queries, the ends of frames. Vulkan's lives inside one render pass and one command buffer, one at a time. So the
// drawing done while any query is open is counted in segments, each a Vulkan query within one pass, broken wherever a
// query opens or closes: every query is the sum of a run of segments per frame.
struct GfxVkOcclusion
{
	GfxVkOcclusion *next;
	bool linked, open;
	u32 first[GFXVK_FRAMES], count[GFXVK_FRAMES];  // its segments in each frame slot not yet added to `samples`
	u64 samples;
	u64 position;                                  // where it was closed (GfxVk_Position)
};
// On the thread that records. GfxDevice::OpenOcclusion and CloseOcclusion break the segment in progress around them.
void GfxVkOcclusion_Open(GfxVkOcclusion *query);
void GfxVkOcclusion_Close(GfxVkOcclusion *query);
void GfxVkOcclusion_Destroy(GfxVkOcclusion *query);  // forgets it, open or not
u64 GfxVkOcclusion_Samples(GfxVkOcclusion *query);   // once its position is reached
bool GfxVkOcclusion_AnyOpen();
bool GfxVkOcclusion_BeginSegment(VkCommandBuffer cmd);
void GfxVkOcclusion_EndSegment(VkCommandBuffer cmd);
// The frame's side: its pool, what a slot still holds taken before it is used again, and the open queries' runs ended.
bool GfxVkOcclusion_CreatePool(GfxVkFrame *frame);
void GfxVkOcclusion_BeginFrame(u32 slot, VkCommandBuffer cmd);
void GfxVkOcclusion_EndFrame(u32 slot);
void GfxVkOcclusion_Shutdown();
void GfxVk_SetError(const char *what, int result);
bool GfxVk_DepthFormatSupported(VkFormat format);  // as a depth target that shaders can sample
