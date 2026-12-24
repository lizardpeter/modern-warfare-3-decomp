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
  221 device call sites in 89 functions (32,941 bytes; `d3d9_functions.tsv` per function, `--progress` for how much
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

The fast files carry D3D9 shader bytecode: 5,168 distinct programs in the multiplayer zones (307 `vs_3_0`, 4,861
`ps_3_0`), no DXBC. `enhanced/gfx_vk/sm3_spirv.cpp`, our own converter, turns each into SPIR-V for the device layer below;
all of them convert and give the results of an interpreter of the original bytecode (docs/shaders.md). D3D9's numbered
constant registers become uniform buffers, its texture and sampler slots descriptors. The shaders can then be decompiled
and rewritten one at a time over time, as planned for Ghosts and BO3.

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
| Pixel centres at integer coordinates (the half-pixel offset) | `GfxDevice::SetPixelCenters` moves the viewport by half a pixel |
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

## The seam

How the Vulkan versions of the functions sit beside the Direct3D ones. The enhanced build's other replacements are always
in force: the loader points the exe's function at the DLL's. The renderer's are a set of their own:

- **`records/vulkan.tsv`** lists every exe function that calls or holds Direct3D objects (153; the voice chat's DirectSound is in it too, marked), with the function that
  takes its place, `Vk_<name>` in `enhanced/gfx_vk/engine/`. `-` with a reason marks one Vulkan never reaches. The build
  prints how many are still to be written: none.
- **The setting** is `+set r_vulkan 1` on the command line, read once before `Com_Init` starts anything
  (`engine/install.cpp`). Then the DLL points all the listed functions at their replacements together. Without it the exe's
  Direct3D code runs untouched. It can't change while the game runs: every texture and buffer belongs to one renderer.
- **All or nothing.** A function left on Direct3D would call methods of a Vulkan object, so while any is still to be
  written, asking for Vulkan ends the game with a message saying so, before anything is changed. The build also refuses a
  replacement from which code nobody has identified can be reached.
- **What a replacement does:** what the original does to the engine's own state, and for the device call the same thing on
  `GfxDevice`. The engine's structures keep their shape; where one holds a Direct3D pointer, Vulkan's object stands behind
  it (`engine/engine.h` has every such pair). The replacement never asks which renderer runs.

Tested by `tests/enhanced/test_vulkan_install.py` (which command lines ask, nothing written unless all can be) and
`tests/vulkan/engine/` (each part natively, on a real Vulkan driver).

## The work, in stages

1. **Reconstruct the back end and verify it against the original**, still on D3D9: the 84 device-calling
   functions, the other ~75 that hold D3D9 objects, and the structures they share (the command buffer state with its
   device at +0x110, images, vertex declarations, techniques and their shaders, the state cache). Roughly 250-350
   functions with their callers' interfaces, tested differentially like everything else.

   How it is tested: `tests/differential/fake_d3d9.py` is a fake `IDirect3DDevice9` whose 119 vtable slots are
   harness stubs (`Machine.com_stubs`); every call is logged with its arguments into compared memory, so a
   reconstruction matches only when it makes the same device calls, in the same order, with the same values (for the
   shader constant setters, the registers' contents; for DrawPrimitiveUP, the vertices; for viewports and rectangles,
   their contents). The interface is `include/gfx_d3d/d3d9_device.h` (methods typed as they are reconstructed).

   **All 89 device-calling functions are rebuilt and match**: 221 of the 221 call sites
   (`tools/renderer/d3d9_calls.py --progress`; `records/functions.tsv` has each one). By file, under `src/gfx_d3d/`:

   | File | What it holds |
   | --- | --- |
   | `r_state.cpp` | Material state, samplers, viewport, scissor, render targets, streams, the dynamic buffers, the code matrices |
   | `r_shade.cpp` | Shaders, their arguments and constants, pass setup, the 2D batch draw, the shader warm-up (a list Vulkan's pipeline cache can warm from) |
   | `r_draw_bsp.cpp`, `rb_tess.cpp` | World surfaces, spark and particle cloud draws |
   | `r_draw_staticmodel.cpp`, `r_draw_xmodel.cpp` | Static and skinned model draws |
   | `r_draw_sunshadow.cpp`, `rb_spotshadow.cpp` | The shadow map passes |
   | `rb_backend.cpp` | The render thread's frame, 2D commands, saved screens, raw pictures, gamma |
   | `r_init.cpp`, `r_buffers.cpp`, `r_rendertarget.cpp` | What a new or reset device needs: buffers, queries, render targets |
   | `r_image.cpp`, `r_model_lighting.cpp`, `r_material.cpp`, `r_state_vertex.cpp` | Textures and their uploads, the model lighting volume, shader creation, vertex layouts |
   | `rb_query.cpp`, `rb_sky.cpp` | Occlusion queries and the sun's sample count |
   | `r_video_convert.cpp` | The back buffer converted to YUV on the GPU and read back |

   The functions that only hold Direct3D objects or call their methods are rebuilt too (the device's life in `r_init.cpp`,
   the swap, releases, fences, the view's order of passes in `rb_draw3d.cpp`).
2. **The shader converter** (done, docs/shaders.md), tested on a software driver; not yet on a real GPU.
3. **The Vulkan back end** in `enhanced/`, on the device layer above. Switched in as a whole behind a setting, with D3D9
   kept until Vulkan matches it ("The seam" above). Done; to be tried on real graphics cards.

   **The state** (done): `enhanced/gfx_vk/d3d9_state.cpp` turns what the engine keeps into what `GfxDevice` takes: the two
   state words into blend, depth-stencil and rasterizer objects, the sampler words into samplers, Direct3D's format
   numbers into formats and component swizzles, vertex declarations into layouts. Three things found on the way:

   - A state word alone doesn't say whether blending is on: `R_ChangeState_0` keeps the last blend's fields when it is
     switched off, and only the reference word still tells (`GfxVkD3d9_ReadStateBits`).
   - Materials do blend into sRGB targets (38 of the 127 pairs of state words in the common, menu, patch and Seatown
     zones), which converts what is there before blending. Those draws go through an sRGB view of the target; the others
     convert in their shader, which leaves the render pass alone.
   - Luminance textures with sRGB reads have no Vulkan format every GPU samples; they will be made A8R8G8B8 when loaded.

   Tested two ways: `tests/vulkan/test_state.cpp` draws with the states and compares the pixels with a model of Direct3D
   9 (blending, depth, stencil and culling, depth bias, 17 texture formats and sRGB forms, samplers, vertex elements);
   `tests/enhanced/test_vulkan_state.py` runs 500 state changes through the original's code on a fake device and compares
   what the device then holds.

   **The rest** (done), under `enhanced/gfx_vk/engine/`:

   | File | What it holds |
   | --- | --- |
   | `engine.h` | What stands behind each Direct3D pointer, and the layer the replacements call |
   | `vk_resources_engine.cpp` | Textures and buffers: loading from any thread in batches of its own, rewriting between draws, dynamic buffers |
   | `vk_draw.cpp` | What is in force brought together at each draw; shaders (one per program, kept across maps) and vertex layouts |
   | `vk_frame.cpp`, `vk_copies.cpp`, `vk_queries.cpp` | The frame, the window, targets, clears, copies and resolves, read back, queries |
   | `window.cpp` | Full screen: the monitor's mode, and what happens on switching to another window |
   | `r_*.cpp`, `rb_*.cpp`, `vk_state.cpp`, `vk_shade.cpp`, `vk_surfaces.cpp`, `vk_material.cpp` | The replacements themselves |

   **The game runs on it.** A private match on Seatown, from the menu to the map, under Wine with Mesa's software driver
   (`startup-smoke.yml` does the same on every push, for both renderers), without a message from the validation layer but
   one about a query of Wine's own. The same view drawn by both renderers differs by 1.3 of 255 on average, all of it
   where something moves (bunting, dust, litter); two Direct3D frames a few seconds apart differ by 2.3. Found by running
   it, and not by the tests before: the post effects switch a render target's sRGB reads on and off between passes
   (1401DB3D0), so each texture has a view for both and the sampler's state picks one.

   **Repeated models at once** (P0053). `Vk_sub_1401D5190` and `Vk_sub_1401D5BC0` draw a surface once for each model of a list, and
   between two of them only vertex shader constants change (R_SetupPassPerPrimArgs has no other kind). So each vertex shader has a second
   form whose b0 holds up to 64 copies of the registers (`GfxVkSm3Options::constantCopies`, as many as `maxUniformBufferRange`
   allows), and reads the one of `gl_InstanceIndex`; the list becomes one instanced draw, in the same order. The copies take the room in
   the upload ring the separate draws took. The second form is another shader to a pipeline, so its pipelines are made on first use.

   Not done or not known yet:

   - It hasn't run on a graphics card or on Windows. Speed isn't measured: a software driver says nothing about it.
   - The shader warm-up at map load draws with whatever state is in force, so most pipelines are still made when a
     material is first seen, which can stutter. A recorded list of pipelines, and a cache on disk, are to replace it.
   - Multisampling, ambient occlusion, the high resolution screenshot and the video capture have only run in tests; a
     player's own view with a weapon, and effects, haven't been compared.
4. **Presentation:** a swapchain with `IMMEDIATE` present, `VK_EXT_full_screen_exclusive`, borderless hardware
   flip, HDR, then Reflex and late latch (flip model was deferred to this, docs/roadmap.md).
