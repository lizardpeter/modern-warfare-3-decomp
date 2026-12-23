# The shaders: Direct3D 9 bytecode to SPIR-V

Stage 2 of the Vulkan renderer (docs/vulkan.md). `enhanced/gfx_vk/sm3_spirv.cpp` converts one Direct3D 9 shader program
(shader models 2 and 3, the bytecode in the fast files) into one SPIR-V module for Vulkan 1.3. It is our own: no
translation layer's or compiler's code is used. It is built into the enhanced DLL; nothing in the game calls it yet.

## What the game has

`tools/renderer/extract_shaders.py` finds every program in the fast files by its own structure and checks the number
against the constant tables the zone holds. In all the multiplayer zones (`--all`): **5,168 distinct programs, 307 vertex
and 4,861 pixel shaders**, all shader model 3.0 (`vs_3_0`, `ps_3_0`), up to 306 instructions; 24,995 counted once per
zone. The six default zones (start-up, menus, common and one map) hold 2,644 of them. The extracted file is game data: it
stays under `build/`.

2,944 pixel shaders read a shadow map. Integer loops (`rep`) are in 4, `if` in 312, derivatives in 2, `texkill` in 2; none
uses predicates, subroutines or relative addressing outside the vertex constants. The converter takes the whole of shader
models 2 and 3 all the same, so a zone or mod with other programs works too; anything malformed is refused with the token
and the reason, never read past its end.

## How a program is laid out in Vulkan

`sm3_spirv.h` has the interface and the bindings: the float registers as one uniform block (b0), integer and boolean
registers as another (b1, only when read), samplers and textures by slot, inputs and varyings at a fixed location for each
semantic, so any vertex shader goes with any pixel shader as in Direct3D 9.

What Direct3D 9 does differently from Vulkan, and where that is handled:

| Direct3D 9 | Here |
| --- | --- |
| Zero times anything is zero, infinities and NaN included | In every product the converter writes (`plainMultiply` turns it off) |
| `rcp`, `rsq` and `log` of zero give the largest float, not infinity | In the instruction |
| Reading a depth texture compares, with an ordinary sampler | A second binding for each 2D sampler (`GFXVK_BINDING_DEPTH`), chosen by which kind of texture is bound |
| Alpha test and `D3DRS_SRGBWRITEENABLE` are render states | Specialization constants (`GfxVkPixelVariant`), part of the pipeline |
| Pixel centres at whole coordinates | The viewport (`GfxDevice::SetPixelCenters`), not the shader |
| Clip space y up | The flipped viewport, not the shader |
| `c[a0.x + n]` past c255 reads zero; a `def` wins over the device's register | In the constant read |

## How it is tested

`python3 tests/vulkan/run.py` (in CI, on Mesa's software driver under the Khronos validation layer) draws with the
converted shaders, reads the results back and compares them with `tests/vulkan/sm3_interp.cpp`: an interpreter of the
original bytecode written from the instructions' documentation, sharing no code with the converter.

- **How close:** programs of exact operations must match to the bit. In others a result may differ by what the rounding
  Vulkan allows amounts to for that program and those inputs, measured by running the interpreter with random rounding
  errors. A result outside that is looked at again with 200 such runs before it counts.
- **Two modes:** a driver may fuse, regroup and cancel arithmetic unless a shader forbids it (a recent Mesa turns
  `x - x` into 0 even where x is infinite). The comparison above is with `options.precise`, which forbids it. The game's
  shaders are then drawn again without it, the way the game will use them (Direct3D 9 drivers had the same freedom), and
  finite results must be within 1/1024, a quarter of an 8-bit colour's step.
- **What isn't compared:** a pixel whose program does what neither API defines: a texture read at NaN (or a cube map
  direction past 2^126), or a gradient in a branch the whole 2x2 quad isn't in. They are counted: 114 in the generated
  programs, 7 of the game's.
- **What runs:** hand-written programs for each instruction and rule (573), generated ones (600), damaged bytecode
  (60,000 programs, against a guard page), alpha test and sRGB variants, the pixel centre rules, and the game's shaders when
  they have been extracted. `spirv-val` checks every module.

| | Programs | Values compared | Different |
| --- | --- | --- | --- |
| Hand-written | 573 | 1,828,124 | 0 |
| Generated | 600 | 910,024 | 0 |
| The game's, default zones | 2,644 | 832,832 | 0 |
| The game's, every multiplayer zone | 5,168 | 1,211,428 | 0 |
| The same, arithmetic left to the driver (within 1/1024) | 5,168 | 1,211,388 | 0 |

A check of the tests themselves: 20 deliberate mistakes put into the converter one at a time (the zero rule, a clamp, a
swizzle, a loop limit, a derivative's sign and so on) were all caught. The hand-written and generated programs also pass
with 12 other random seeds.

These hold on two versions of the software driver (Mesa 25.2 with LLVM 20 and 26.2 with LLVM 22).

What this doesn't show: how the shaders run on a real GPU (NVIDIA, AMD, Intel), or what they cost there. The inputs are
random, not the game's, and the textures small. Many of the values compared are zero or not finite, where a match says
less: about 43% in the game's shaders, 80% or more in the test programs. The single-player zones aren't extracted.
