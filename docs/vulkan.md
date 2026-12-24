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

   Not done or not known yet:

   - It hasn't run on a graphics card or on Windows. Speed isn't measured: a software driver says nothing about it.
   - The shader warm-up at map load draws with whatever state is in force, so most pipelines are still made when a
     material is first seen, which can stutter. A recorded list of pipelines, and a cache on disk, are to replace it.
   - Multisampling, ambient occlusion, the high resolution screenshot and the video capture have only run in tests; a
     player's own view with a weapon, and effects, haven't been compared.
4. **Presentation:** a swapchain with `IMMEDIATE` present, `VK_EXT_full_screen_exclusive`, borderless hardware
   flip and HDR (written, below; to be tried on Windows), then Reflex and late latch (flip model was deferred to this,
   docs/roadmap.md).

## Presentation (P0044)

`vk_device.cpp` makes the swap chain, `vk_present.cpp` says with what beyond plain Vulkan, `engine/window.cpp` decides when.

- **How settings are applied.** The menus write `ui_r_*`, `options_graphics_set.cfg` copies them to `r_mode`, `r_displayMode`,
  `r_displayRefresh`, `r_vsync`, `r_aaSamples` (all latched), and `vid_restart` (1400D00B0) runs `R_Shutdown(1)` and
  `R_BeginRegistration` again: window, device and swap chain are all new. Nothing else applies them. The game only restarts them from the menus: in a match
  `vid_restart` does nothing (14033A360), and what was chosen applies after it.
- **`r_displayMode 0`.** The Store build turns it into 1 as it registers the setting (B0056); `install.cpp` changes that one
  jump, with Vulkan only.
- **One thread.** Drivers send the window messages while they take or give back a monitor and while a swap chain is made for
  it, and wait for the answers. So all of it happens on the window's thread, the main one, with the render thread stopped:
  in `Vk_R_CheckLostDevice`, where the original reset a lost device. The render thread only notes that the monitor or the
  surface was lost and shows nothing until then. Where the main thread waits for the render thread (`sub_140288EE0`,
  `sub_1401E04D0`) it answers messages *sent* to its windows, never input.
- **The states.** Window in front: mode set if it differs (`CDS_FULLSCREEN`, which Windows undoes when a process ends, however
  it ends), window over the monitor, swap chain made with `VK_FULL_SCREEN_EXCLUSIVE_APPLICATION_CONTROLLED_EXT` and the
  monitor's handle, monitor taken (20 tries, 100 ms apart, frames shown meanwhile). Another window in front: given back,
  mode restored, minimised. Without the extension, or refused for this monitor or window: a plain swap chain on the same
  window; the log says which, once.
- **`VK_ERROR_SURFACE_LOST_KHR`** from any call: the surface and swap chain are made again, retried each frame until it works.
- **V-Sync off** asks for `IMMEDIATE`, which tears; `MAILBOX` and then `FIFO` only where the driver doesn't list it. In
  exclusive full screen the list is asked for with the monitor (`vkGetPhysicalDeviceSurfacePresentModes2EXT`).
- **Borderless and the hardware flip.** Nothing in Vulkan asks for it. Windows shows a window's buffers without composing
  (independent flip) when the swap chain is a flip-model one, the window covers the monitor, nothing is drawn over it, and the
  buffer's size and format suit the display hardware. Whether a Vulkan swap chain is flip-model is the driver's choice:
  on NVIDIA the control panel's "Vulkan/OpenGL present method", "Prefer layered on DXGI Swapchain". The renderer's part is a
  window of exactly the monitor's size, never topmost, `OPAQUE` alpha, and no full screen request at all: "disallowed" would
  forbid drivers what they do by themselves for such windows. PresentMon's `PresentMode` column tells what it came to
  (Hardware: Independent Flip, Hardware: Legacy Flip, or Composed).
- **DPI.** The exe's manifest declares PerMonitorV2, so sizes are the monitor's pixels; nothing is needed.

`tests/vulkan/engine/test_window.cpp` runs it on a stand-in for Windows (two monitors, modes, focus, messages between threads)
and for a driver with the extension over the real one's headless swap chains.

## HDR (P0045)

**What the game leaves to show.** Of the 2,368 pixel shaders in the default zones all but two write colours without a clamp. World
and model shaders add up linear light with no upper bound; it is the 8-bit target that cuts it at white. Effects add in
the target, which cuts the sum. The sky is a texture's square, so it never passes white. The scene is drawn straight into the back
buffer; post effects (blur, film, depth of field) read a copy of it and of the two that do clamp, one draws a detail map and one reads the depth, neither the picture.

**Why the targets aren't simply floats.** Blending happens in both spaces: mostly on the stored, sRGB-curved values, but
38 of 127 state words blend with sRGB writes, decoded. Only an sRGB format does both, and there is none with more than 8 bits.
Ten bits (A2R10G10B10) hold nothing above white.

**So each target has two images** (`gfx_wide.h`): the 8 bits, written exactly as without HDR, and floats beside them, written by the
same draws as a second attachment (the converted shaders' output at location 1, `GfxVkPixelVariant::wide`) with the curve
continued past 1. Blending in the second differs from the first where a draw blends decoded or over a sum that was cut, so it is
*settled* before anything uses it: where the 8 bits are below white it may differ by half a step (that is the
precision 8 bits lose), where they are white it says how much more there was. Draws that read a target run twice, once per kind.
After the scene (`VkHdr_EndScene`) the picture is brought to units of the interface's white; the interface is drawn on that.

**Out.** `wide/show_pq.ps` or `show_scrgb.ps`: gamma ramp (full screen only, all 16 bits), sRGB curve off, times white in nits;
above the brighter of the two whites the largest channel is bent towards the peak, `peak - start` wide, hue kept; then
BT.709 to BT.2020 and ST 2084, or scRGB (1.0 = 80 nits). HDR10 is preferred: half scRGB's size.

**When.** `r_hdr 1`, and DXGI says the monitor is in HDR mode (`IDXGIOutput6::GetDesc1`, asked again when a display changes): a driver
offers the formats on monitors shown as SDR too. Otherwise SDR, and the log says why. It goes on and off between frames, without a
restart.

**Rules for other code.** Anything that adds passes on the scene's targets has to go through `GfxDevice` or `VkTexture_StretchRect`; a
copy made with raw commands misses the second image. What reads the back buffer for a picture (screenshots, video) reads
the 8 bits, which are the SDR picture. Pipelines have another key with HDR on (`wideDraw`, a second format): a list of
pipelines recorded without HDR doesn't warm them.

`tests/vulkan/engine/test_hdr.cpp`: the 8 bits are the same to the bit with HDR on and off, with 1 and 4 samples, with and without post
effects; the output is within 0.75 of a 10-bit step of the formulas worked out in doubles (rounding alone is 0.5).
