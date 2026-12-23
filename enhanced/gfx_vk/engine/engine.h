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
struct VkTexture
{
	GfxVkImage image;
	GfxVkD3d9Format format;
	u32 d3dFormat;
	u32 usage;                     // D3DUSAGE: 1 render target, 2 depth-stencil, 0x200 dynamic
	u32 pool;                      // D3DPOOL: 0 default, 1 managed, 2 system memory
	int references;                // AddRef and Release: 0 frees it (deferred until the GPU is done)
	u8 *shadow;                    // the texels on the CPU, for a texture that is locked or in system memory; or null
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
	VkBuffer current;
	VkDeviceSize currentOffset;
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
void VkTexture_Release(VkTexture *texture);
VkGeometryBuffer *VkGeometryBuffer_Create(u32 size, bool index, bool dynamic);
void *VkGeometryBuffer_Lock(VkGeometryBuffer *buffer, u32 offset, u32 size, u32 d3dLockFlags);
void VkGeometryBuffer_Unlock(VkGeometryBuffer *buffer);
void VkGeometryBuffer_Release(VkGeometryBuffer *buffer);
// Records the writes waiting (any thread's): VkRecording calls it when a frame starts and before the first draw after new
// ones came.
void VkResources_Flush(VkCommandBuffer cmd);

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
