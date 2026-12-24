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
#include "sm3_spirv.h"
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
	VkTexture *next, **link;       // every texture there is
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
	VkGeometryBuffer *next, **link;  // every buffer there is
};

inline VkTexture *VkTextureOf(IDirect3DBaseTexture9 *texture) { return (VkTexture *)texture; }
inline VkTexture *VkTextureOf(IDirect3DSurface9 *surface) { return (VkTexture *)surface; }
inline VkGeometryBuffer *VkBufferOf(IDirect3DVertexBuffer9 *buffer) { return (VkGeometryBuffer *)buffer; }
inline VkGeometryBuffer *VkBufferOf(IDirect3DIndexBuffer9 *buffer) { return (VkGeometryBuffer *)buffer; }
// MaterialVertexShader::prog.vs, MaterialPixelShader::prog.ps. Made by VkShader_Create, one for each different program:
// materials, zones and maps that hold the same bytecode share it, and it lives until VkDraw_Shutdown, so its pipelines are
// still there when a map comes back.
struct VkEngineShader
{
	GfxVkShader *shader;
	u32 readConstants[GFXVK_SM3_FLOAT_CONSTANTS / 32];  // bit n: c<n> is read (all of them, where any is through a0)
	u32 floatConstants;            // how many of c0 up the program reads (GfxVkSm3Shader::floatConstantCount)
	bool intConstants;             // it reads integer or boolean registers (GfxVkSm3IntBlock, b1)
	u16 samplers;                  // bit n: s<n> is sampled
	// Vertex shaders: the same program reading c<n> from its instance's copy (GfxVkSm3Options::constantCopies), and how many
	// copies it takes; null and 0 where not even two fit. VkDraw_Models draws with it.
	GfxVkShader *instanced;
	u32 instances;
	u32 instanceStride;            // the registers from one copy to the next
};
inline VkEngineShader *VkShaderOf(IDirect3DVertexShader9 *shader) { return (VkEngineShader *)shader; }
inline VkEngineShader *VkShaderOf(IDirect3DPixelShader9 *shader) { return (VkEngineShader *)shader; }
// MaterialVertexStreamRouting::decl. Made by VkLayout_Create, shared and kept like the shaders.
inline const GfxVkVertexLayout *VkLayoutOf(IDirect3DVertexDeclaration9 *decl) { return (const GfxVkVertexLayout *)decl; }

// ---- recording (vk_frame.cpp) ----------------------------------------------------------------------------------
// The device the render thread records with. Direct3D takes calls at any time, so the first use after a present starts
// the next frame; null when that fails (the GPU is lost: the game ends with the reason).
GfxDevice *VkRecording();
// The command buffer of the frame being recorded, outside any render pass: for copies and barriers.
VkCommandBuffer VkCommands();
// Gives the GPU what the frame has recorded so far; the frame goes on. For the CPU to wait on results within a frame.
void VkFrame_Flush();
// Whether a point in the GPU's work (GfxVk_Position) lies in the frame this thread is recording, not yet given to the GPU.
bool VkFrame_Holds(u64 position);
// Ends the frame without showing it, if one is being recorded: for work that no present follows (a frame the front end gave
// up). The next use starts another. What Direct3D keeps from call to call (the targets, viewport and scissor below) stays.
void VkFrame_Submit();

// ---- the renderer and its window (vk_frame.cpp) ----------------------------------------------------------------
// In place of IDirect3D9::CreateDevice's D3DPRESENT_PARAMETERS.
struct VkRendererParms
{
	void *window;                  // HWND
	u32 width, height;             // the back buffer's
	u32 d3dFormat;                 // 0x15, A8R8G8B8
	u32 multiSampleType;           // D3DMULTISAMPLE_TYPE, one VkRenderer_SampleCount has
	bool fullscreen;               // Direct3D's Windowed is FALSE: only then the gamma ramp is applied
	bool vsync;
	bool validation;               // tests
	const char *surfaceExtension;  // tests; null: the platform's
};
// Starts Vulkan on a window, with a back buffer. False: nothing is left started, and *error (kept until the next call) says
// why; other settings may be tried.
bool VkRenderer_Start(const VkRendererParms *parms, const char **error);
// In place of IDirect3DDevice9::Reset: another size, format, sample count, mode or V-Sync on the same window. Nothing made
// is lost but the back buffer, its content and the targets set.
bool VkRenderer_Reset(const VkRendererParms *parms, const char **error);
// The swap chain made again for the window as it is now (vk_present.h: exclusive full screen or not), by the window's thread
// while no other uses the renderer. False: not yet; the frames after try again.
bool VkRenderer_RemakeSwapChain();
// The engine's own textures, buffers, queries and shaders must have been released, after VkRenderer_WaitIdle.
void VkRenderer_Stop();
// Submits what is recorded and waits until the GPU has finished everything.
void VkRenderer_WaitIdle();
// For dx.device and GfxCmdBufPrimState::device, which the engine compares with null: not null while the renderer runs, and
// never to be called.
IDirect3DDevice9 *VkRenderer_Device();
// The samples a D3DMULTISAMPLE_TYPE asks for, when the GPU has them for colour (A8R8G8B8, R32F), depth and stencil; 0 when it
// doesn't (IDirect3D9::CheckDeviceMultiSampleType). After VkRenderer_Start.
u32 VkRenderer_SampleCount(u32 multiSampleType);
// The game's back buffer (GetBackBuffer), with a reference more. An image of our own, of the size, format and samples asked
// for whatever the window is; presenting brings it to the window.
VkTexture *VkRenderer_BackBuffer();
// Ends the frame and shows the back buffer: stretched over the window, resolved, through the gamma ramp. A minimised window
// is just not shown to. The back buffer keeps its content.
void VkFrame_Present();
// IDirect3DDevice9::SetGammaRamp. Kept in windowed mode, where Direct3D 9 leaves the desktop's ramp alone.
void VkRenderer_SetGammaRamp(const D3DGAMMARAMP *ramp);
bool VkRenderer_ShowsGammaRamp();  // full screen

// ---- render targets (vk_frame.cpp) -----------------------------------------------------------------------------
// What Direct3D 9 keeps of them, from call to call and frame to frame.
// SetRenderTarget: target 0 sets the viewport and the scissor rectangle to all of it, its size as given (a depth-only pass
// has none of its own: null, or a texture without an image). Others are used up to the first that is null.
void VkTargets_SetColor(u32 index, VkTexture *texture, u32 width, u32 height);
void VkTargets_SetDepthStencil(VkTexture *texture);
void VkTargets_SetViewport(int x, int y, int width, int height, float minZ, float maxZ);
void VkTargets_SetScissor(int x, int y, int width, int height);
void VkTargets_SetScissorTest(bool enable);  // D3DRS_SCISSORTESTENABLE
// Clear: `flags` D3DCLEAR (1 target, 2 z, 4 stencil), `color` a D3DCOLOR (A8R8G8B8), stored as sRGB with srgbWrite
// (D3DRS_SRGBWRITEENABLE). Rectangles, or all with null; only within the viewport and, with its test on, the scissor
// rectangle. False, and nothing cleared, when a depth or stencil asked for isn't there, as in Direct3D 9.
bool VkTargets_Clear(u32 flags, const RECT *rects, u32 count, u32 color, float z, u32 stencil, bool srgbWrite);
// A texture that is about to be freed is a target no more (VkTexture_Release calls it).
void VkTargets_Forget(const VkTexture *texture);

// ---- copies (vk_copies.cpp) ------------------------------------------------------------------------------------
// StretchRect between level 0 of two textures; null rectangles are whole. `d3dFilter`: 0 none, 1 point, 2 linear. Resolves,
// scales and converts; depth only whole and unscaled. False, and nothing copied, where Direct3D 9 fails (a rectangle outside
// its surface, the same surface twice) or the GPU can't. Render targets are made with VK_IMAGE_USAGE_TRANSFER_SRC,
// TRANSFER_DST and SAMPLED besides the attachment's, other textures with the first and last.
bool VkTexture_StretchRect(VkTexture *from, const RECT *fromRect, VkTexture *to, const RECT *toRect, u32 d3dFilter);
// GetRenderTargetData, then LockRect: the texels of a render target of one sample, rows `rowPitch` bytes apart. Waits for the
// GPU to finish everything recorded so far.
bool VkTexture_ReadBack(VkTexture *from, void *texels, u32 rowPitch);

// Frees the video conversion's shaders and vertex layout (r_video_convert.cpp).
void VkVideoConvert_FreeShaders();

// ---- queries (vk_queries.cpp) ----------------------------------------------------------------------------------
// Behind IDirect3DQuery9 *. Issue and Release belong to the thread that records; GetData to any.
struct VkQuery;
inline VkQuery *VkQueryOf(IDirect3DQuery9 *query) { return (VkQuery *)query; }
VkQuery *VkQuery_Create(u32 d3dQueryType);  // 8 event, 9 occlusion; null: another type, or out of memory
void VkQuery_Issue(VkQuery *query, u32 flags);  // D3DISSUE: 1 end, 2 begin
// 0 (S_OK) with the event's TRUE or the samples counted in *data (null: not wanted), or 1 (S_FALSE) while the GPU isn't there
// yet. Never a lost device. With D3DGETDATA_FLUSH (1) on the thread that records the frame, what is recorded is given to the
// GPU, so that polling ends; without, a query in a frame not yet ended stays unfinished.
long VkQuery_GetData(VkQuery *query, void *data, u32 size, u32 flags);
void VkQuery_Release(VkQuery *query);

// ---- resources (vk_resources_engine.cpp) -----------------------------------------------------------------------
struct VkTextureParms
{
	u32 width, height, depth;
	u32 levels;                    // 0: down to 1 x 1
	u32 usage, pool, d3dFormat;
	u32 samples;                   // D3DMULTISAMPLE_TYPE: 0 and 1 are one
	bool cube, volume;
	bool srgbReads;                // GfxImage::flags & 1 as it is made: a luminance texture is made for sRGB reads or not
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
// Stands for a colour target of Direct3D's 'NULL' format, which has a size and no texels: no image. Null: out of memory.
VkTexture *VkTexture_CreateNone(u32 width, u32 height);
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
// These take what the original gives the device and the engine's caches don't hold (or not at every draw); everything else
// (state words, shaders, vertex declaration, streams, index buffer, render target) is read from GfxCmdBufState by the draw,
// so a replacement that changes one of those only writes the engine's cache. The render thread's alone.

// Direct3D 9's float registers of each stage, as SetVertexShaderConstantF and SetPixelShaderConstantF leave them.
void VkConstants_Set(GfxVkStage stage, u32 firstRegister, const float *values, u32 count);
// The same for a matrix the late latch may turn (vk_latch.h): `kind` is VkLatch_MatrixKind's, 0 for one it doesn't.
void VkConstants_SetMatrix(u32 firstRegister, const float *values, u32 count, u32 kind);
// D3DRS_DEPTHBIAS and D3DRS_SLOPESCALEDEPTHBIAS.
void VkState_SetDepthBias(float bias, float slopeScaledBias);
// Samplers by Direct3D's numbers: 0-15 the pixel shader's, 0x101-0x104 the vertex shader's (D3DVERTEXTEXTURESAMPLER0 on).
// SetTexture: null for none. A bound texture is kept (references) until something else is bound, as Direct3D does.
void VkState_SetTexture(u32 sampler, IDirect3DBaseTexture9 *texture);
// SetSamplerState, all of a sampler's at once: a decoded word (GfxCmdBufState::decodedSamplerState).
void VkState_SetSampler(u32 sampler, u32 decoded);
void VkState_SetMipBias(float bias);  // D3DSAMP_MIPMAPLODBIAS, which the engine sets alike on every sampler
// Gives the device everything in force that it doesn't have yet (states, shaders, constants, streams), then draws. What
// can't be drawn ends the game with the reason (Com_Error). `prim` is a GfxCmdBufState's.
void VkDraw_Indexed(const GfxCmdBufPrimState *prim, u32 baseIndex, u32 triangles);
// The same geometry drawn once for each of `models` that differ only in the vertex shader's constants, in one draw where that
// saves something (r_vkModelInstancing). For each in turn: set its constants, then VkDraw_Model; VkDraw_ModelsEnd after the
// last. Nothing else may change or be drawn in between.
void VkDraw_ModelsBegin(const GfxCmdBufPrimState *prim, u32 baseIndex, u32 triangles, u32 models);
void VkDraw_Model();
void VkDraw_ModelsEnd();
void VkDraw_Up(const GfxCmdBufPrimState *prim, u32 d3dPrimitiveType, u32 primitives, const void *vertices, u32 stride);
extern const dvar_t *r_vkModelInstancing;
struct VkDrawStats
{
	u64 modelDraws, models;        // draws of several models since the start, and the models in them
};
extern VkDrawStats vkDrawStats;
// For code that sets shaders, constants, textures or states on the GfxDevice itself (the video's drawing): the next draw
// gives it all of its own again.
void VkDraw_Forget();
// Unbinds the textures and destroys the shaders and layouts. The GPU must be done. Before GfxVk_Shutdown.
void VkDraw_Shutdown();

// The shader of a Direct3D 9 program (tokens: at most this many are read) and a vertex declaration's layout, from any
// thread. One that can't be made ends the game with its name and the reason, and returns null. There is nothing to release:
// what the original releases, a replacement only forgets.
VkEngineShader *VkShader_Create(GfxVkStage stage, const u32 *program, u32 tokens, const char *name);
const GfxVkVertexLayout *VkLayout_Create(const D3DVERTEXELEMENT9 *elements);
// For the pipelines made ahead (vk_pipelines.h), from any thread. The shader made from the program with this hash
// (GfxVkShader::identity; its instanced variant has one of its own), or null: not loaded. A layout by its content: the one VkLayout_Create gives; null: out of memory.
const GfxVkShader *VkShader_Find(const u64 hash[2]);
u32 VkShader_Count(double *milliseconds);  // how many there are, and the time converting and making them took
const GfxVkVertexLayout *VkLayout_Shared(const GfxVkVertexLayout *description);
// What a draw's state words, whether blending is on (the reference word's 0x700) and its targets ask of d3d9_state.h; the
// depth bias is left alone. Returns whether it is drawn through the target's sRGB form (GfxDevice::SetSrgbWrite).
bool VkDraw_RenderState(const u32 activeStateBits[2], u32 blends, bool pixelShader, const VkTexture *color,
	const VkTexture *depth, GfxVkD3d9RenderState *state);

// ---- starting (install.cpp) ------------------------------------------------------------------------------------
// Whether this run of the game draws with Vulkan: "+set r_vulkan 1" on its command line.
bool VkRenderer_Requested(const char *commandLine);
// Points the exe's functions at their Vulkan replacements. Before the renderer starts, on the game's only thread. False
// when the exe isn't the one the table was made for: nothing is changed then.
bool VkRenderer_Install();
