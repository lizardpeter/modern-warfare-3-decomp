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
state objects, a table of pipelines found by what is in force and made on threads of their own ("Pipelines" below), and `GfxDevice`, the device the rebuilt back end will draw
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
   | `vk_latch.cpp` | The late latch (below) |
   | `window.cpp` | Full screen: the monitor's mode, and what happens on switching to another window |
   | `r_latency.cpp` | The frame's start and its number, the low latency modes (below) |
   | `r_*.cpp`, `rb_*.cpp`, `vk_state.cpp`, `vk_shade.cpp`, `vk_surfaces.cpp`, `vk_material.cpp` | The replacements themselves |

   **The game runs on it.** A private match on Seatown, from the menu to the map, under Wine with Mesa's software driver
   (`startup-smoke.yml` does the same on every push, for both renderers), without a message from the validation layer but
   one about a query of Wine's own. The same view drawn by both renderers differs by 1.3 of 255 on average, all of it
   where something moves (bunting, dust, litter); two Direct3D frames a few seconds apart differ by 2.3. Found by running
   it, and not by the tests before: the post effects switch a render target's sRGB reads on and off between passes
   (1401DB3D0), so each texture has a view for both and the sampler's state picks one.

   Direct3D 9 filters each face of a cube map by itself; Vulkan does over their edges unless told not to
   (`VK_EXT_non_seamless_cube_map`, used where the driver has it). Thin lines at the corners of the sky in pictures made
   here are Mesa's software driver: with anisotropic filtering it reads the wrong mip level where a face ends (measured: level
   2.0 for 0.5; right without anisotropy).

   **Repeated models at once** (P0058). `Vk_sub_1401D5190` and `Vk_sub_1401D5BC0` draw a surface once for each model of a list, and
   between two of them only vertex shader constants change (R_SetupPassPerPrimArgs has no other kind). So each vertex shader has a
   second form whose b0 holds up to 64 copies of the registers (`GfxVkSm3Options::constantCopies`, as many as
   `maxUniformBufferRange` allows), and reads the one of `gl_InstanceIndex`; the list becomes one instanced draw, in the same order.
   The late latch turns the matrices in each copy as it does those of separate draws. The second form is another shader to a
   pipeline: `VkPipelines_ZoneLoaded` queues the pipelines of every model the map has more than one of with it, and the list of
   earlier runs knows it by an identity of its own.

   Not done or not known yet:

   - It hasn't run on a graphics card or on Windows. Speed isn't measured: a software driver says nothing about it.
   - Multisampling, ambient occlusion, the high resolution screenshot and the video capture have only run in tests; a
     player's own view with a weapon, and effects, haven't been compared.
   **Pipelines** are made ahead of the draws (P0047): the section below.
4. **Presentation:** a swapchain with `IMMEDIATE` present, `VK_EXT_full_screen_exclusive`, borderless hardware
   flip and HDR are written (P0050, P0051; to be tried on Windows), the low latency modes and the late latch are done: their
   sections below.

## Presentation (P0050)

`vk_device.cpp` makes the swap chain, `vk_present.cpp` says with what beyond plain Vulkan, `engine/window.cpp` decides when.

- **How settings are applied.** The menus write `ui_r_*`, `options_graphics_set.cfg` copies them to `r_mode`, `r_displayMode`,
  `r_displayRefresh`, `r_vsync`, `r_aaSamples` (all latched), and `vid_restart` (1400D00B0) runs `R_Shutdown(1)` and
  `R_BeginRegistration` again: window, device and swap chain are all new. Nothing else applies them. The game only restarts them from the menus: in a match
  `vid_restart` does nothing (14033A360), and what was chosen applies after it.
- **`r_displayMode 0`.** The Store build turns it into 1 as it registers the setting (B0066); `install.cpp` changes that one
  jump, with Vulkan only.
- **One thread.** Drivers send the window messages while they take or give back a monitor and while a swap chain is made for
  it, and wait for the answers. So all of it happens on the window's thread, the main one, with the render thread stopped:
  in `Vk_R_CheckLostDevice`, where the original reset a lost device (in a match `R_SyncGpu` calls it, every frame). The render thread only notes that the monitor or the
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

## HDR (P0051)

**What the game leaves to show.** Of the 2,368 pixel shaders in the default zones all but two write colours without a clamp. World
and model shaders add up linear light with no upper bound; it is the 8-bit target that cuts it at white. Effects add in
the target, which cuts the sum. The sky is a texture's square, so it never passes white. The scene is drawn straight into the back
buffer; post effects (blur, film, depth of field) read a copy of it. Of the two shaders that do clamp, one draws a detail map and
one reads the depth: neither touches the picture.

**Why the targets aren't simply floats.** Blending happens in both spaces: mostly on the stored, sRGB-curved values, but
38 of 127 state words blend with sRGB writes, decoded. Only an sRGB format does both, and there is none with more than 8 bits.
Ten bits (A2R10G10B10) hold nothing above white.

**So each target has two images** (`gfx_wide.h`): the 8 bits, written exactly as without HDR, and floats beside them, written by the
same draws as a second attachment (the output at location 1 of a second module, converted for the first pipeline that needs
it, `GfxVkShader_KeepForWide`; `GfxVkPixelVariant::wide`) with the curve
continued past 1. Blending in the second differs from the first where a draw blends decoded or over a sum that was cut, so it is
*settled* before anything uses it: where the 8 bits are below white it may differ by half a step (that is the
precision 8 bits lose), where they are white it says how much more there was. Draws that read a target run twice, once per kind.
After the scene (`VkHdr_EndScene`) the picture is brought to units of the interface's white; the interface is drawn on that.

**Out.** `wide/show_pq.ps` or `show_scrgb.ps`: gamma ramp (full screen only, all 16 bits), sRGB curve off, times white in nits;
above the brighter of the two whites the largest channel is bent towards the peak, `peak - start` wide, hue kept; then
BT.709 to BT.2020 and ST 2084, or scRGB (1.0 = 80 nits). HDR10 is preferred: half scRGB's size.

**When.** `r_hdr 1`, and DXGI says the monitor is in HDR mode (`IDXGIOutput6::GetDesc1`, asked again when a display changes): a driver
offers the formats on monitors shown as SDR too. Otherwise SDR, and the log says why. It goes on and off between frames, without a
restart. As it goes on, every target gets its second image at once (`VkHdr_Target`) and the renderer's own passes run on it
(`GfxVkWide_Prepare`), so no image and none of their pipelines is left to be made in a match.

**Rules for other code.** Anything that adds passes on the scene's targets has to go through `GfxDevice` or `VkTexture_StretchRect`; a
copy made with raw commands misses the second image. What reads the back buffer for a picture (screenshots, video) reads
the 8 bits, which are the SDR picture. The scene's pipelines are others with HDR on (`GfxVkPipelineKey::wideDraw`, a second
format): "Pipelines" below says how they are known ahead.

`tests/vulkan/engine/test_hdr.cpp`: the 8 bits are the same to the bit with HDR on and off, with 1 and 4 samples, with and without post
effects; the output is within 0.75 of a 10-bit step of the formulas worked out in doubles (rounding alone is 0.5).
A match on Seatown with the PQ picture taken from the screen and decoded: the median difference to the same view without HDR is
0.8 of 255 (what moves between the two pictures is the rest), 0.5% of it is brighter than white (the sun, its glow, glints), up
to 670 nits of a monitor's 1,000.

## Pipelines

Direct3D's driver compiles what a draw needs when it first sees it; so does Vulkan's when a pipeline is made, but there the
renderer decides when. `vk_pipeline.cpp` has the table, the queue and the threads; `engine/vk_pipelines.cpp` knows what will
be drawn with; `engine/load_hooks.cpp` is where the game's loading tells it.

**What a pipeline is made of.** The two shaders, the vertex layout, blending and the colour mask, fill or wireframe, the
targets' formats and samples, points, lines or triangles, and the pixel variant (alpha test, sRGB in the shader, which
samplers have a depth texture). The depth and stencil state, culling and the depth bias are set between draws instead (dynamic
states every Vulkan 1.3 driver has; `GfxDevice::FlushStates` gives only what changed): the 231 pipelines a short match on
Seatown made before are 190 this way, and the bias settings and the shadow maps' own bias can't make new ones.

**What will be drawn with** comes from three places, made in this order:

1. *The list of earlier runs*, `players2\vulkan\pipelines.bin`: every pipeline a draw used, said by content
   (`VkPipelineRecord`): the programs by the 128-bit hash `VkShader_Create` keeps them under, the layout, formats and states as
   Vulkan's numbers. When a program is made, the pipelines that name it and whose other program is there are queued. One for
   another number of samples than the back buffer's stays in the list and isn't made; neither is one that was only drawn
   with HDR on while it is off, or the other way round. When HDR goes on or off, the list and the materials are gone through
   again for the new state (`VkPipelines_SetHdr`).
2. *The materials loaded.* `VkPipelines_QueueMaterial` takes the way a draw takes, from a material's technique set (the one the
   detail settings remap it to), its state words and its passes. What the material doesn't say itself:

   | Technique type | Render target | Vertex types |
   | --- | --- | --- |
   | 0 depth prepass, 5-51 | the scene | `wc/` materials: the world (2, or 2 + the set's format with flag 0x20); `mc/`: models (1); others: 0, 1 and 14 for effects, 1 and 2 when lit |
   | 1 float Z | `R_RENDERTARGET_FLOAT_Z` | as above, and instanced models (15) |
   | 2 shadow map | the shadow map (no colour) | the same |
   | 4 unlit: 2D and full screen effects | the frame buffer, and a post effect target (one sample); `build_floatz...`: float Z; `ssao_...`: ambient occlusion's | 0 |
   | 25-40 lit, instanced | the scene | 15 |

   The code images 6 and 7 (the sun's and the spot lights' shadow maps) are depth textures, the others aren't. Not made: the
   developers' views (45-50, 52, 53) and 3, coloured shadow maps.

   With HDR on, a pipeline for a target that gets a second image (`VkHdr_GetsSecond`) is the one that writes both; or two, one
   for each time through, when the pass reads a code image that is such a target (8 to 12 and 27: feedback, after the sun, the
   resolved scene, the two post effects', the picture in picture's) and its depth state lets it go twice (`GfxVkWide_DrawsTwice`).
3. *The rare part of the same*, last: directional fog, omnidirectional and dynamic lights, thermal sights. Not on a software
   driver (Mesa's keeps about a megabyte for each pipeline).

Seatown with the zones it needs gives 2,009 different pipelines, about 900 of them not rare (the zones of Dome and Interchange, counted
offline, about 100 fewer); a short match draws with about 190. No list comes with the build: the materials cover what one would hold. Of the 190 pipelines of the first Seatown match
measured, 189 follow from the zones' own data by the rules as first written, and the other one gave the float Z rule for
type 4.

With HDR on (a build that takes the window's for an HDR one, Seatown, Wine): 4 pipelines were made by draws, all as the game
starts (three of them the renderer's own passes), none in the match, with and without a list; the materials cover the rest.
HDR switched off in the match queued the other 684 at once, and no draw had to make one that wasn't queued.

**When.** `Material_OverrideTechniqueSets` (1401E7D60) remaps the technique sets after zones were loaded; its two calls are
hooked, and when it had something to do every material there is goes through 2 and 3 (in passes shared by thousands of
materials, so a few milliseconds). The loading screen ends in `CL_FirstSnapshot` (1400C61F0), which makes the client active;
`CL_SetCGameTime`'s call of it is hooked too. The original already lets snapshots that aren't active go by there and asks again
at the next one, so the hook does the same while pipelines of 1 and 2 are still to be made, for at most `r_vkPipelineWait`
milliseconds. Frames, network and sound go on meanwhile. Demos aren't held.

**The threads** (`r_vkPipelineThreads`; by default half as many as the processor has, 1 to 8) run at the lowest priority but
idle; at the game's while the loading screen waits for nothing else; and in a match only the first one goes on with what is
left. A pipeline has one state (queued, being made, ready, failed) under one lock which nobody holds while making one, so it is
made once. A draw finds a ready one without a lock. One that is queued the draw makes itself, at once; one being made it waits
for, and raises that thread's priority until it is done.

**The game's own warm-up** (1401BC4A0, a triangle with each pass while only 2D is drawn) does nothing with Vulkan: it would
make pipelines for whatever state is in force.

**The driver's cache** (`VkPipelineCache`) is in `players2\vulkan\driver_<vendor>_<device>.bin`, given back only when it is whole
(a checksum of ours), of the same driver version and with Vulkan's own header for this GPU: a driver checks the header itself, and
trusts the rest.

**The files** are written by the first of the threads, at most every 10 seconds when something changed, and at the end: to a
temporary file that then replaces the old one. The list holds at most 8,192 pipelines (280 bytes each: the record, the run of
the game it was last drawn in, whether with HDR, without or both, a check), the ones not drawn for longest making room; a damaged or cut off file loses only the
entries it lost, and what an entry says is checked against what the GPU can do before a driver sees it. Both files may be
deleted at any time.

**In the log** (`OutputDebugString`): one line when materials were looked through, one when the loading screen ends (shaders
converted, pipelines made ahead and left, how long it waited, made by draws so far), and one for each draw that had to make or
wait for a pipeline: how long, and the material, technique, vertex type and target, which is all that is needed to add a rule.

**For other parts of the renderer:** a draw that doesn't go through the engine's materials makes its pipeline when first drawn
(the gamma ramp's and other drawn copies at start-up). A new render target for materials, another format for one, or another
code image with a depth format needs its row in the table above (`TargetsOf`, `QueuePass`). Shaders, layouts and blend states
must live until `VkPipelines_Stop`, which `VkDraw_Shutdown` calls first.

**Shader conversion** stays on the loading thread: SPIR-V for all 2,644 programs of the start-up zones, common and Seatown took
0.33 to 0.54 s in all, a program 0.12 to 0.21 ms, under Wine on two shared 2.3 GHz cores: a small part of a load, and later zones
only convert what is new.

## Low latency

P0048, `r_lowLatency` (the player's side is in docs/enhanced-build.md), after black-ops-2-decomp's docs/low-latency.md.

### Where a frame waits

The original's frame in a match: Com_Frame reads the keys (Com_EventLoop), runs the server and the client, reads the keys
again, and in SCR_UpdateFrame calls CG_DrawActiveFrame, which half way through waits for the GPU and the frame cap (R_SyncGpu),
reads the mouse and makes the commands (CL_Input), then builds the scene and hands it to the render thread
(R_IssueRenderCommandsBegin). So the mouse is fresh and the keys are as old as the wait (B0058).

With Vulkan every wait comes first, from a call hook on Com_Frame's call to the frame (`Enhanced_ComFrame`). The mouse is still
read where it was, so it is no older; the keys and the clock are read after the wait too.

| Moment | Thread | What happens |
| --- | --- | --- |
| `R_LatencyFrameStart` | main | the frame's number; the waits, in the order below |
| Com_EventLoop, twice | main | keys and mouse buttons |
| `R_SyncGpu` (CL_SyncGpu) | main | nothing left to wait for (`r_frameSynced`); the window's changes (`R_CheckLostDevice`); the sound, if it is due |
| `R_LatencyInputRead` (IN_Frame) | main | the mouse |
| `Vk_LatencyHandsOver`, `Vk_LatencyHandedOver` (sub_1401DF650) | main | the number goes with the frame, by `endSwapFrame` |
| `Vk_LatencyTaken` (RB_BeginFrame) | render | `gfxVkLatency.drawn` |
| `GfxVk_EndFrame` | render | submission and present, with the number |

The waits, in `R_LatencyFrameStart`:

1. **The engine's limits.** The GPU at most one frame behind, as the original, with mode 0; two with the others, which keep the
   queue short themselves, the built-in one once it knows how long frames take (one costs frames when the main thread, the render thread and the GPU each take a good part of
   the frame's time: at 2 ms each, 2.9 ms a frame instead of 2.1). And the hand-over to the render thread free, which the
   original finds out after the input (B0061). It costs nothing: the render thread can't start on the frame earlier anyway.
2. **The vendor's sleep**, for modes 2 to 4.
3. **The frame cap** (P0022's cadence). One of the two caps: Reflex is told the interval (`minimumIntervalUs`) and Anti-Lag 2 the
   rate (`maxFPS`), so by the time their sleep returns the cap has passed and this adds nothing; it only holds a driver that ignores it.
4. **The built-in mode's wait.**

The render thread's wait for the GPU before each present (RB_SwapTimeout) is gone: Vulkan gets the frame's work in one piece with
the present, and the GPU stood still meanwhile (B0060).

### The modes

- **Reflex** (`vk_latency.cpp`): `vkLatencySleepNV` and a wait on its timeline semaphore, a tenth of a second at most; markers for
  simulation, input, submission and present; the frame's number chained to each of its submissions
  (`VkLatencySubmissionPresentIdNV`) and as the present id (`VK_KHR_present_id`). The swap chain is made for it
  (`VkSwapchainLatencyCreateInfoNV`), and each new one is put in the mode again.
- **Anti-Lag 2:** `vkAntiLagUpdateAMD` at the frame's start and before its present with the same number; off once when another mode
  is chosen.
- **Built-in** (`enhanced/frame_pacer.h`): a thread waits for each submission on the device's timeline semaphore and notes when it
  finished. From that and the hand-overs the pacer knows how long a frame takes on each thread and on the GPU, and when the
  render thread and the GPU will be free; it starts the next frame so that it arrives just then, less a margin of 0.2 ms and one and a
  half times how much the times vary.

Modes are chosen by the extensions a driver has, never by its vendor. A frame drawn again (loading screens) goes without a
number, since present ids must go up.

`r_latency.h` has the frame's number on both threads (`R_LatencyFrame`, `gfxVkLatency.drawn`) and when it read the mouse
(`R_LatencyInputTime`). The late latch reads the mouse again right before the frame's last submission, after all these waits.

### Checked

- `tests/vulkan/engine/test_pacer.cpp`: the pacer on this frame simulated, from CPU-bound to GPU-bound, steady and uneven, with a
  present that returns, waits for the frame or waits for the display. Never more than 4 % of the frame rate; against mode 0, less
  latency or more frames everywhere, but for up to 3 % latency where the times vary by 15 %. 1.5 + 1 ms on the CPU and 4 ms on
  the GPU: 8.0 ms to 6.7. 0.8 + 1.2 and 8: 16.0 to 10.2.
- `test_latency_driver.cpp`: a driver that says it has the vendors' extensions, played by the test: what is enabled, every call in
  order with its number, a new swap chain, a frame in two submissions, one drawn twice, one not shown, a driver that never answers.
- `test_latency_frame.cpp`: `r_latency.cpp` on the test's own clock, engine, GPU and Windows waits.
- `tests/enhanced/test_latency.py` and `test_vulkan_frame.py`: the hook, nothing without Vulkan, the render thread's frame.
- The game under Wine with the software driver, a private match on Seatown, switching every 12 seconds between the way it was before
  (waits in the middle of the frame, RB_SwapTimeout), mode 0 and mode 1. The averages, milliseconds:

  | | Mouse read to submission | to the end on the GPU | Frame |
  | --- | --- | --- | --- |
  | In the match, before | 825 | 1582 | 810 |
  | mode 0 | 736 | 1467 | 733 |
  | mode 1 | 334 | 1004 | 690 |
  | In the menus, before | 99 | 204 | 110 |
  | mode 0 | 109 | 227 | 123 |
  | mode 1 | 62 | 176 | 118 |

  Other programs shared the two processor cores that also stood in for the GPU, so only the comparison counts, and between "before" and
  mode 0 not even that.
- Not checked: the vendors' real drivers, a graphics card, Windows. The machine this was built on has none of them.

## The late latch

**P0049.** A frame reads the mouse when it starts, and is then built, recorded and queued for some milliseconds before the GPU
draws its scene. The late latch turns the frame's camera by what the mouse did in the meantime. From black-ops-2-decomp's P0165; the
arithmetic (`enhanced/include/enhanced/camera_latch.h`) and the way the GPU reads the mouse are its, the rest is made for this engine.

| `r_lateLatch` | When the camera is turned |
| --- | --- |
| 0 | not at all |
| 1 | by the render thread, as it submits the frame |
| 2 (default) | by the GPU, when it reaches the frame's scene: also what the mouse did while the frame waited in the queue and its shadow maps were drawn |

It changes what is drawn, never what is played: the counts are read without being taken (`CameraLatch_MouseNow`), the next frame
takes them in CL_MouseMove as always, and a shot goes where the command says.

### Where the camera is in the constants

Black Ops 2 has its camera at fixed places in constant buffers that all shaders share, so its shaders read it through a turn. Direct3D 9
shaders each have their registers where their pass's arguments put them. But the engine sets every one of them, from a code
constant's number, in one function (`SetVertexConstantFromCode`, vk_shade.cpp). So `VkLatch_MatrixKind` knows of each matrix as it is
set whether it ends in the scene's clip or view space or starts from it, and `VkConstants_SetMatrix` remembers the registers. When a
draw's registers are copied into the upload ring, the matrices among them are put on a list: place, form, rows.

The list is worked off on the GPU, by a compute shader recorded ahead of the scene and dispatched indirectly, as the list is only
complete when the frame is submitted. It turns the matrices in the ring, where the draws then read them:

- **No shader, pipeline or draw differs.** Two passes that have to agree on depth to the bit (the depth prepass and what it is for) read the same
  bits, turned the same way. With no movement nothing is written at all, so the frame is the one without the latch, to the bit.
- **What a shader makes from the matrix turns with it:** the place on the screen where it looks up the resolved scene or the float
  depth. Shadow lookups go through the world and stay.
- **Shared constants just work:** what is listed is a copy in the ring, however many draws read it.
- **It costs** a few nanoseconds a draw on the CPU (one word written) and one dispatch, 64 matrices a group, on the GPU. Turning
  thousands of matrices on the render thread before the submission would have delayed the very submission that is to be late.

A clip position turned about the eye is the old one times one 4 x 4 matrix, whatever world matrix came before it. What the passes ask for (every
technique set of the default zones, and a scan of all other multiplayer zones):

| Code matrix | Registers | Passes in the default zones | Turned by |
| --- | --- | --- | --- |
| View projection, transposed | c0-c3 | 11,318 of 12,018 | mixing its rows (they are the clip coordinates) |
| World view projection, transposed | c0-c3 | 693 | the same |
| World view, transposed (particle clouds, the red dot sight) | c4, c12, c20 | 10 | mixing its rows by the view's rotation |
| World view's inverse, and its transpose | c12, c28 | 235, 2 | the same rotation, rows mixed or each row |
| Inverse view projection, transposed (`post_light`) | c4 | 1 | each row by the inverse turn |
| World, projection, shadow and outdoor lookup | | | not turned |

No pass asks for a part of a matrix that couldn't be turned by itself; one that did would be drawn unturned, and the log would say so.

### What turns

- **Turned:** what is drawn with the scene's own view parms: world, models, players, effects, the sky, in the float depth pass, the
  prepass and the lit passes; and the squares the CPU places in clip space with the camera (the sun, its glare, the occlusion queries).
- **Not turned, because it moves with the camera:** the weapon (`R_ChangeDepthHackNearClip`'s 2) and the sprites of its muzzle flash. Those are in one mesh with
  all other effects, so FXIR_DrawSpriteElems' sprites that move with an effect bolted to the weapon get a run of their own with a mark in front
  (`Enhanced_DrawSpriteElement`), and the draw that finds the mark takes its constants unturned. The smoke it leaves behind turns with the world.
- **Not turned, because it doesn't look through the camera:** shadow maps, 2D, post effects, a picture in picture.
- **A frame late, as without the latch:** names over players' heads and objective markers, which are 2D pictures. Sprites and particle
  clouds face where the camera was: up to the turn's angle, a fraction of a degree.

### Culling

What the camera may turn to must not have been culled. R_RenderScene gives R_GenerateSortedDrawSurfs two views, one to cull with and one to
draw with (`r_lockPvs` needs them apart); `Enhanced_GenerateSortedDrawSurfs` widens the first. The effects' own planes are widened alike
(`Enhanced_FX_SetupCamera`). There is room for 1.5 degrees plus twice what the view turned this frame, at most 12, and the latch stops there. The sun's shadow
maps are fitted to the camera, which stays the frame's own.

### When it keeps its hands off

CL_MouseMove says whether the mouse alone turns the view (not while strafing with it, without mouse look, or where a speed limit holds the turn back). The scene
also has to be the predicted player's (not a killcam, someone spectated, a demo, third person), and the player free to turn: not frozen, dead,
linked, prone, mantling, on a ladder, on a turret or in a vehicle. And the mouse has to go to the game, not to a menu, the console or another window. The pitch
stops where the game's does. A high resolution screenshot is never latched. Otherwise the scene is drawn as if `r_lateLatch` were 0.

### The view's own angles (B0062)

Commands are made at fixed 5 ms ticks (P0033), and the predicted player looks where the newest command does. The view was made from that: above
200 frames a second it only turned with some of the frames, by movement up to 5 ms old. `Enhanced_CalcViewValues` now makes it from
the angles the frame's own mouse movement gave, which is also what the latch has to start from. So far with Vulkan only.

### How it is checked

- `tests/vulkan/engine/test_latch.cpp`, on a real driver under the validation layers: 24 scenes of some 200 draws, made through converted shaders
  that use the matrices in each of the ways above. Latched, by the CPU and by the GPU, in one submission and in several, each is the scene
  drawn with the camera really turned (at most 10 pixels of 65,536 differ by more than a step, on edges), and without a movement the unlatched one to the bit. The
  mouse is read at the submission (CPU) or when the GPU gets there, also when the report comes after the submission; a torn record gives the submission's counts.
- `tests/enhanced/test_late_latch.py`, on the game's own code in emulation: `d` counts more turn the camera to where CL_MouseMove would have put it with them in
  the frame; every corner of the turned view is culled for; each case above where it must keep off, it does; the weapon's sprites are kept apart.
- In the game, `r_lateLatchTest 1` turns the camera late by `r_lateLatchTestYaw` and `r_lateLatchTestPitch` degrees, `2` turns the frame's own view by
  them: the two pictures have to be the same.
