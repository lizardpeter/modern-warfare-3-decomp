# A native Vulkan renderer: the map

The goal (docs/roadmap.md): the Store build's Direct3D 9 renderer replaced by native Vulkan, with no translation layer
(no DXVK, and no D3D9-on-Vulkan shim of our own either). That means rewriting the renderer's back end, the code that
talks to D3D9, to talk to Vulkan, which needs that code reconstructed first. This page measures it.

## The renderer in the Store exe

- **Where:** the renderer's code lies at 1401A8000-14020C570 (LTCG keeps it together): about 1,085 functions, 398 KB,
  about 9% of the exe. Its front end (scene, culling, materials, lights) only fills command buffers and never calls
  D3D9; it stays as it is. The Xbox 360 reference's `gfx_d3d/` has 2,185 functions in 115 files, but its back end is
  Xenos-specific, so only the front end matches by name (120 Store functions matched so far, docs/matching.md).
- **The D3D9 device boundary** (`tools/renderer/d3d9_calls.py` → `analysis/iw5mp_ship/renderer/d3d9_calls.tsv`):
  214 device call sites in 84 functions (30,735 bytes; `d3d9_functions.tsv` per function, `--progress` for how much
  is rebuilt and verified, as the Black Ops 3 repo's tool reports; kept current by CI). It is narrow:
  - **Draws:** one `DrawIndexedPrimitive` site (1401FF320) for everything indexed, plus five `DrawPrimitiveUP` and one
    `DrawPrimitive`.
  - **State:** 64 `SetRenderState` and 18 `SetSamplerState` sites behind the engine's state cache; stream, index,
    vertex-declaration, texture, shader and shader-constant setters (about 75 sites).
  - **Resources:** `CreateTexture`, cube and volume textures, vertex and index buffers, render targets, depth surfaces,
    queries, vertex declarations, shaders (about 40 sites).
  - **Frame and copies:** `BeginScene`/`EndScene`, `StretchRect`, `UpdateTexture`, `GetRenderTargetData`, gamma.
- **Beyond the device:** about 160 renderer functions make COM calls of any kind, 409 sites in all. On top of the
  device calls these are texture, surface, buffer and query methods (`LockRect`, `Lock`, `GetSurfaceLevel`,
  `GetData`, `Release`) and the device's lifecycle (`TestCooperativeLevel`, `Reset`, `Present`; R_CheckLostDevice
  1401DE2A0). Their vtable slots overlap other interfaces', so the tool doesn't list them; they are found function by
  function.
- **Outside the renderer:** the screenshot capture (140217320) and the video drawing at 14021BF30/14021C3D0 (its own
  vertex and pixel shaders) also draw with D3D9.

## Shaders

The fast files carry D3D9 shader bytecode: `code_post_gfx_mp.ff` alone holds 102 `vs_3_0` and 126 `ps_3_0`
programs (and a few `ps_2_x`/`ps_2_0`), no DXBC. Each has a CTAB constant table (named constants and their
registers), which gives the layout of the uniform data a Vulkan pipeline needs. Other zones carry their own techsets;
the full count across the game isn't measured yet.

The plan, as for Ghosts and BO3: our own converter from D3D9 shader model 3 to SPIR-V (offline, run on the fast
files, cached), then the shaders decompiled and rewritten one at a time over time. D3D9's numbered constant
registers become uniform buffers or push constants; its texture and sampler slots become descriptors.

## The device layer (exists)

`enhanced/gfx_vk` is the Black Ops 3 repo's Vulkan device layer, ported (lizardpeter/black-ops-3-decomp,
docs/vulkan.md there for each design choice): plain Vulkan 1.3 called through its own function table (`vk_api.h`), the
loader (`vulkan-1.dll`, which the GPU driver installs) opened by name at start-up, no SDK and no import library.
Instance and device, a block memory allocator, frames with fences, a per-frame upload ring, retire lists, the swap
chain (immediate present with V-Sync off, then mailbox, then FIFO), shaders with per-stage descriptor set layouts,
state objects, a pipeline cache keyed by what is in force, and `GfxDevice`, the device the rebuilt back end will draw
with. It is built into the enhanced DLL (its malloc, realloc, free, LoadLibraryA, GetProcAddress and
OutputDebugStringA resolve through the Store exe's own imports); nothing in the game calls it yet.

Written there for Direct3D 11's binding model, it takes Direct3D 9's as follows:

| Direct3D 9 | GfxDevice |
| --- | --- |
| Render states set one at a time (`SetRenderState`), combined by the driver at each draw | Blend, depth-stencil and rasterizer state objects built from the render states in force; a draw looks up its pipeline by them |
| Float constant registers per stage (`c0-c255` vertex, `c0-c223` pixel), set by range | One constant block per stage in the frame's upload ring: the registers a draw's shader reads, copied when they changed |
| Samplers and textures `s0-s15`, sampler states per sampler | Samplers and textures by slot; sampler objects made from the sampler states in force, cached |
| Vertex declarations, `SetStreamSource` with strides, `SetStreamSourceFreq` | Vertex layouts, vertex buffers per stream (strides dynamic), instancing from the stream frequencies |
| `Lock`/`Unlock` with `D3DLOCK_DISCARD` | Writes into the upload ring, bound by offset; static buffers uploaded once |
| `BeginScene`/`EndScene`, `SetRenderTarget`, `Clear`, `StretchRect` | Dynamic rendering passes, clears and copies with tracked image layouts |
| Pixel centres at integer coordinates (the half-pixel offset) | The rebuilt functions add Direct3D 9's half-pixel offset where the original's shaders and screen-space quads expect it: checked against the original's output, not assumed |
| Device loss (`TestCooperativeLevel`, `Reset`) | No loss in Vulkan: a resize recreates the swap chain; the device-lost paths go |
| Clip space y up, clockwise front | Kept: the viewport is flipped (negative height) |

Engine structures don't change shape: where the original stores an `IDirect3D...` pointer, the Vulkan build stores its
own object in the same field.

**Tested on a real driver** (`tests/vulkan/run.py`, in CI): the same sources, built natively with clang, run on this
machine's Vulkan (Mesa's llvmpipe in CI) under the Khronos validation layer, where any validation message fails the
run. A dispatch fills a texture and a buffer, three draws with different constants, depth and blend states sample it,
and the frame is read back and compared pixel for pixel; a swap chain on a headless surface is presented to and
resized; the upload ring's overflow is checked. (Ported with the layer; in Black Ops 3 a mutation check caught 8 of 8.)
The Khronos headers are in `include/_external/vulkan` (1.3.275, unmodified, Apache-2.0).

## The work, in stages

1. **Reconstruct the back end and verify it against the original**, still on D3D9: the 87 device-calling
   functions, the other ~75 that hold D3D9 objects, and the structures they share (the command buffer state with its
   device at +0x110, images, vertex declarations, techniques and their shaders, the state cache). Roughly 250-350
   functions with their callers' interfaces, tested differentially like everything else.

   How it is tested: `tests/differential/fake_d3d9.py` is a fake `IDirect3DDevice9` whose 119 vtable slots are
   harness stubs (`Machine.com_stubs`); every call is logged with its arguments into compared memory, so a
   reconstruction matches only when it makes the same device calls, in the same order, with the same values (for the
   shader constant setters, the registers' contents; for DrawPrimitiveUP, the vertices; for viewports and rectangles,
   their contents). The interface is `include/gfx_d3d/d3d9_device.h` (methods typed as they are reconstructed). Done
   so far: in `src/gfx_d3d/r_state.cpp`, the material state path (`sub_140200340`, `R_ChangeState_0`,
   `R_ChangeState_1`, `R_HW_SetBlend`, `R_ForceSetPolygonOffset`, both stencil op setters), creating the shaders
   (`Load_CreateMaterialPixelShader`, `Load_CreateMaterialVertexShader` and their per-asset forms, in
   `src/gfx_d3d/r_material.cpp`), textures (`Image_Create1DTexture_PC`, `Image_Create2DTexture_PC`,
   `Image_CreateCubeTexture_PC` and the zone loader's `Load_Texture`, in `src/gfx_d3d/r_image.cpp`), vertex
   declarations (`Load_BuildVertexDecl`, `sub_140202610`, in `src/gfx_d3d/r_state_vertex.cpp`; the exe's
   `s_streamSourceInfo` has every vertex layout, for Vulkan's vertex input state) and fullscreen render targets
   (`R_InitFullscreenRenderTargetImage`, in `src/gfx_d3d/r_rendertarget.cpp`), the frame's begin and end
   (`RB_BeginFrame`, `sub_1401DE540`), the saved screen copy and the gamma ramp (`RB_SaveScreenCmd`,
   `RB_SetGammaRamp`), in `src/gfx_d3d/rb_backend.cpp`, the skinned model draw (`R_DrawXModelSkinnedModelSurf`, in
   `src/gfx_d3d/r_draw_xmodel.cpp`), the state reset (`R_InitCmdBufState`) and shader unbinding (`sub_1401B8160`,
   `sub_1401B8190`, `sub_1401B81C0`), buffer creation (`R_AllocDynamicVertexBuffer`, `R_AllocStaticVertexBuffer`,
   `sub_1401C1FE0`, `R_InitDynamicVertexBufferState` and the per-frame buffers' `R_CreateDynamicBuffers`, in
   `src/gfx_d3d/r_buffers.cpp`), the dynamic index and vertex buffers (`R_SetIndexData`, `R_SetVertexData`,
   `R_LockIndexBuffer` and `R_UnlockIndexBuffer`, against fake buffers whose locked memory is compared; other device
   objects, such as queries, textures and surfaces, are generic fakes whose method calls are logged), render target
   switching and copying (`R_SetRenderTarget`, `sub_1401B0120`, `Image_GetSurface`), the occlusion queries' creation
   (`sub_1401B7110`), the viewport (`R_SetViewport`, `R_GetViewport`, `R_UpdateViewport`, and `sub_1401FF360`, the
   viewport update with the PC's `r_scaleViewport`), the depth range, scissor, stream and draw helpers
   (`R_SetStreamSource`, `sub_140200760` for dynamic meshes, `R_ChangeDepthRange`, `R_HW_SetScissor`,
   `R_HW_EnableScissor`, `R_HW_EnableScissor2D`, `R_HW_DisableScissor`, `R_DrawIndexedPrimitive`,
   `R_ClearAllStreamSources`, `R_DisableSampler`, the PC's fixed render states `sub_140200660`) and the samplers
   (`R_SetSampler`, `R_SetSamplerState`, `R_HW_SetSamplerState`, `R_HW_ForceSamplerState`); in
   `src/gfx_d3d/r_shade.cpp`, `R_SetPixelShader`, `R_SetVertexShader`, the PC's shader warm-up (`sub_1401BC4A0`,
   which draws a dummy triangle per pass and vertex declaration so the driver builds everything up front: Vulkan's
   pipeline cache will warm from the same list) the shader arguments (`R_SetPassPixelShaderStableArguments`,
   `R_SetupPassCriticalPixelShaderArgs`, `R_SetPassVertexShaderStableArguments`, `R_SetupPassPerPrimArgs`,
   `R_SetPassShaderObjectArguments`, `R_SetVertexShaderConstantFromCode`, `R_SetPassShaderStableArguments`,
   `R_SetSamplerFromMaterial`; `R_GetCodeMatrix`, `R_UploadWaterTexture` and `R_OverrideGrayscaleImage` are still
   fakes) the pass setup (`R_SetupPass`, `R_UpdateVertexDecl`, `R_SetupPassPerObjectArgs`) and the 2D batch draw that
   runs all of it (`RB_EndTessSurface`); in `src/gfx_d3d/r_draw_bsp.cpp`, the world's vertex streams
   (`R_SetStreamsForBspSurface`); in `src/gfx_d3d/r_draw_staticmodel.cpp`, the static model draws (`sub_1401D5190`,
   `sub_1401D5BC0`, and `sub_1401D5E90` from the static model cache) and a static model surface's buffers
   (`sub_1401D6FE0`, with the PC's per-zone vertex and index buffers from `src/database/db_registry.cpp`): 68
   functions, 155 of the 214 call sites (`tools/renderer/d3d9_calls.py --progress`).
2. **The shader converter**, independent of stage 1: it needs only the fast files.
3. **The Vulkan back end** in `enhanced/`, on the device layer above: pipelines built from D3D9's loose render state (with a cache), descriptors,
   format mapping (DXT, luminance and the rest), MSAA resolves, sRGB, depth formats, queries, the video and
   screenshot paths. Switched in as a whole behind a setting, with D3D9 kept until Vulkan matches it.
4. **Presentation:** a swapchain with `IMMEDIATE` present, `VK_EXT_full_screen_exclusive`, borderless hardware
   flip, HDR, then Reflex and late latch (flip model was deferred to this, docs/roadmap.md).
