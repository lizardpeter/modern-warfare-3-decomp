// gfx_vk/engine/engine.h: the Vulkan renderer's side of the engine (docs/vulkan.md, "The seam").
//
// The functions here take the place of the exe's functions that call Direct3D 9, one for one: records/vulkan.tsv pairs
// them. Each does what the original does to the engine's own state (GfxCmdBufState and the rest stay the record of what
// is in force) and gives GfxDevice what the original gives the device. They are installed together when the game starts
// with Vulkan (install.cpp), so none of them checks which renderer runs, and without Vulkan the game never reaches them.
//
// The engine's structures keep their shape. Where the original keeps a Direct3D object, Vulkan keeps its own behind the
// same pointer: the casts are below, and are the only place that knows.
#pragma once

#include "gfx_device.h"
#include "d3d9_state.h"
#include "gfx_d3d/r_state.h"

// ---- what stands behind the engine's Direct3D pointers ---------------------------------------------------------
// GfxImage::texture (IDirect3DBaseTexture9 *), and every surface of one (GfxRenderTarget::color and ::depthStencil,
// Image_GetSurface's result): an IDirect3DSurface9 * is the texture's own pointer, as the engine only ever takes level 0.
struct VkTextureBox  // texels of one level of one face
{
	u32 face, level;
	u32 x, y, z, width, height, depth;
};

struct VkTexture
{
	GfxVkImage image;              // none (image.image is null) for a texture in system memory
	GfxVkD3d9Format format;        // the image's: a luminance one with sRGB reads is A8R8G8B8's
	u32 d3dFormat;                 // the one asked for, which writes and locks use
	u32 usage;                     // D3DUSAGE: 1 render target, 2 depth-stencil, 0x200 dynamic
	u32 pool;                      // D3DPOOL: 0 default, 1 managed, 2 system memory
	int references;                // AddRef and Release: 0 frees it (deferred until the GPU is done)
	u8 *shadow;                    // the texels on the CPU, for a texture that is locked or in system memory; or null

	// The rest is vk_resources_engine.cpp's own.
	u32 width, height, depth, levels, faces;
	u32 blockSize, blockBytes;     // d3dFormat's
	bool expandLuminance;          // texels become A8R8G8B8 on their way to the image
	bool shadowPartial;            // the shadow holds only what was written since the texture was first used
	int locks;
	u64 batch;                     // the last upload batch that writes the image; 0: none
	u16 written[6];                // by face, the levels a batch wrote since the last barrier between copies
	// What of the shadow the image (or for system memory, VkTexture_Update's destination) doesn't have yet.
	u16 dirtyLevels[6];            // by face, the levels all of which changed
	VkTextureBox *dirty;
	u32 dirtyCount, dirtyCapacity;
	VkTexture *nextWaiting;        // the list VkResources_Flush empties
	bool waiting;
};

// The engine's vertex and index buffers (IDirect3DVertexBuffer9 *, IDirect3DIndexBuffer9 *).
struct VkGeometryBuffer
{
	GfxVkBuffer buffer;
	u32 size;
	bool dynamic;                  // rewritten during a frame (D3DLOCK_DISCARD, D3DLOCK_NOOVERWRITE)
	int references;
	// Where a draw finds byte 0 of what the game last wrote: `buffer` and 0 for a static one; a dynamic one's place moves
	// with each D3DLOCK_DISCARD.
	// So a draw reads these two when it is recorded, however long the buffer has been set.
	VkBuffer current;
	VkDeviceSize currentOffset;

	// The rest is vk_resources_engine.cpp's own.
	VkBufferUsageFlags usage;
	u8 *locked;                    // a static buffer's contents between Lock and Unlock
	bool filled;                   // a static buffer was unlocked, a dynamic one locked
	u64 batch;                     // as VkTexture's
	struct VkSpareBuffer *spares;  // a dynamic buffer's earlier places, reused when the GPU is done with them
	u32 spareCount, spareCapacity;
};

inline VkTexture *VkTextureOf(IDirect3DBaseTexture9 *texture) { return (VkTexture *)texture; }
inline VkTexture *VkTextureOf(IDirect3DSurface9 *surface) { return (VkTexture *)surface; }
inline VkGeometryBuffer *VkBufferOf(IDirect3DVertexBuffer9 *buffer) { return (VkGeometryBuffer *)buffer; }
inline VkGeometryBuffer *VkBufferOf(IDirect3DIndexBuffer9 *buffer) { return (VkGeometryBuffer *)buffer; }
// MaterialVertexShader::prog.vs, MaterialPixelShader::prog.ps
struct VkEngineShader
{
	GfxVkShader *shader;
	u32 floatConstants;            // how many of c0 up the program reads (GfxVkSm3Shader::floatConstantCount)
	bool intConstants;             // it reads integer or boolean registers (GfxVkSm3IntBlock, b1)
	u16 samplers;                  // bit n: s<n> is sampled
};
inline VkEngineShader *VkShaderOf(IDirect3DVertexShader9 *shader) { return (VkEngineShader *)shader; }
inline VkEngineShader *VkShaderOf(IDirect3DPixelShader9 *shader) { return (VkEngineShader *)shader; }
// MaterialVertexStreamRouting::decl
inline const GfxVkVertexLayout *VkLayoutOf(IDirect3DVertexDeclaration9 *decl) { return (const GfxVkVertexLayout *)decl; }

// ---- recording (vk_frame.cpp) ----------------------------------------------------------------------------------
// The device the render thread records with. Direct3D takes calls at any time, so the first use after a present starts
// the next frame; null when that fails (the GPU is lost: the game ends with the reason).
GfxDevice *VkRecording();
// The command buffer of the frame being recorded, outside any render pass: for copies and barriers.
VkCommandBuffer VkCommands();

// ---- resources (vk_resources_engine.cpp) -----------------------------------------------------------------------
struct VkTextureParms
{
	u32 width, height, depth;
	u32 levels;                    // 0: down to 1 x 1
	u32 usage, pool, d3dFormat;
	u32 samples;                   // D3DMULTISAMPLE_TYPE: 0 and 1 are one
	bool cube, volume;
	bool srgbReads;                // GfxImage::flags & 1
};
VkTexture *VkTexture_Create(const VkTextureParms *parms);  // null: GfxVk's error says why
// Texels for a box of one level of one face, in the Direct3D format, as Direct3D locks lay them out. From any thread: they
// reach the GPU before anything recorded afterwards by the render thread reads the texture.
bool VkTexture_Write(VkTexture *texture, u32 face, u32 level, u32 x, u32 y, u32 z, u32 width, u32 height, u32 depth,
	const void *texels, u32 rowPitch, u32 slicePitch);
// LockRect and LockBox of a whole level, for textures the game locks (dynamic and managed ones) and those in system memory:
// the texels as the last writes left them (zeros at first), rows and slices the pitches apart. Null when it can't be locked:
// a render target, or one filled by VkTexture_Write alone, whose texels are only on the GPU.
u8 *VkTexture_Lock(VkTexture *texture, u32 face, u32 level, u32 *rowPitch, u32 *slicePitch);
// changed: the whole level may have been written. False when nothing was, or VkTexture_AddDirtyBox was told each box.
void VkTexture_Unlock(VkTexture *texture, u32 face, u32 level, bool changed);
void VkTexture_AddDirtyBox(VkTexture *texture, const VkTextureBox *box);
// UpdateTexture: what changed in a system memory texture since the last time (all of it the first), into another of its
// size and format.
bool VkTexture_Update(VkTexture *source, VkTexture *destination);
void VkTexture_AddReference(VkTexture *texture);
void VkTexture_Release(VkTexture *texture);
VkGeometryBuffer *VkGeometryBuffer_Create(u32 size, bool index, bool dynamic);
// As Direct3D's; size 0 is to the buffer's end. A static buffer is locked once, to fill it (the game does no more with
// one): a second lock fails, with null.
void *VkGeometryBuffer_Lock(VkGeometryBuffer *buffer, u32 offset, u32 size, u32 d3dLockFlags);
void VkGeometryBuffer_Unlock(VkGeometryBuffer *buffer);
void VkGeometryBuffer_Release(VkGeometryBuffer *buffer);
// Records the writes waiting (any thread's), outside a render pass: VkRecording calls it when a frame starts and before the
// first draw after new ones came. What is loaded into a texture or buffer no frame has used yet doesn't wait here: it goes
// to the GPU in submissions of its own, ahead of the frame.
void VkResources_Flush(VkCommandBuffer cmd);
extern u32 vkResourcesWaiting;  // textures with writes for VkResources_Flush
inline bool VkResources_Waiting() { return __atomic_load_n(&vkResourcesWaiting, __ATOMIC_ACQUIRE) != 0; }

// ---- drawing (vk_draw.cpp) -------------------------------------------------------------------------------------
// Direct3D 9's float registers of each stage, as SetVertexShaderConstantF and SetPixelShaderConstantF leave them.
void VkConstants_Set(GfxVkStage stage, u32 firstRegister, const float *values, u32 count);
// What the engine sets on the device apart from the state words (d3d9_state.h).
void VkState_SetDepthBias(float bias, float slopeScaledBias);
// Gives the device everything the engine's caches say is in force (states, shaders, constants, streams), then draws.
void VkDraw_Indexed(const GfxCmdBufPrimState *prim, u32 baseIndex, u32 triangles);
void VkDraw_Up(const GfxCmdBufPrimState *prim, u32 d3dPrimitiveType, u32 primitives, const void *vertices, u32 stride);

// ---- starting (install.cpp) ------------------------------------------------------------------------------------
// Whether this run of the game draws with Vulkan: "+set r_vulkan 1" on its command line.
bool VkRenderer_Requested(const char *commandLine);
// Points the exe's functions at their Vulkan replacements. Before the renderer starts, on the game's only thread. False
// when the exe isn't the one the table was made for: nothing is changed then.
bool VkRenderer_Install();
