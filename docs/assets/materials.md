# Materials

Reader: `tools/assets/material.py` (`read(view, header, techsets)`). Checked by `tests/assets/test_materials.py`;
every material of all 43 MP zones passes.

## Layout

Material (0x80, Load_Material 1400FAB90): info (name, gameFlags, sortKey, atlas size, draw surface, surface type
bits), `stateBitsEntry[54]` (per technique type, an index into stateBitsTable, 0xFF for none), the counts, the
technique set, the texture table (0x10 each), the constant table (0x20 each), the state bits table (8 each).

## Textures

MaterialTextureDef: nameHash, the name's first and last characters, samplerState, semantic, and an image (or, for
semantic 11, a water_t: Load_water_t 140105D30). The name is only a hash: `(c | 0x20) ^ hash * 33` over the bytes,
from 0, the hash the renderer compares a shader argument's nameHash with (1401FC080). The names (`TEXTURE_NAMES`)
are the shaders' sampler names without "Sampler" (colorMapSampler -> colorMap): colorMap, colorMap2, detailMap,
normalMap, specularMap, heatmap, dustMap and the ocean maps; every hash in the 43 zones is one of them and agrees
with both stored characters.

The sampler state (140200BD0, with the filter table 140200C70 builds): bits 0-2 the filter (1 nearest, 2 linear, 3
and 4 anisotropic of at least 2x and 4x, by the r_texFilter dvars), bits 3-4 the mip filter (0 none, 1 nearest, 2
linear), bits 5, 6, 7 clamp U, V, W (wrap otherwise).

## Techniques

The 54 technique types (`TECHNIQUES`): the Xbox 360 PDB's MaterialTechniqueType (37) with the PC's 16 instanced lit
types after LIT_OMNI_SHADOW_DFOG and DEBUG_BUMPMAP_INSTANCED last; the technique names stored in the zones agree
(types 25-40 are the "lp_i_..." techniques, 41-43 "l_spot", "l_omni", "l_spot_shad", 49 "wireframe_solid", 51
"thermal", 53 "debug_bumpmap_i"). A material's technique set is often a stub (',name') resolved from common_mp
(`Techsets`).

Each pass names its vertex declaration and shaders and lists its arguments. Argument types, from how the renderer
sets them (1401FC080 for the vertex shader, 1401FBD00 for the pixel shader): 0 material vertex constant, 1 literal
vertex constant, 2 material vertex texture, 3 material pixel texture, 4 code vertex constant, 5 code pixel texture,
6 code pixel constant, 7 material pixel constant, 8 literal pixel constant. Material arguments name a texture or
constant of the material by hash; the test requires every one to be found.

## Render state

GfxStateBits.loadBits decoded as R_SetState (140200340) programs Direct3D 9: colour write (bits 27, 28), alpha test
(bit 11 off; 12-13: greater than 0, less than 128, at least 128: 1401FE9A0), cull (14-15: none, back, front),
blending when bits 8-10 are set (ops from 1404995A0, factors from 140499570 for colour 0-7 and alpha 16-23 and
24-26), sRGB write (30), wireframe (31); depth write (loadBits[1] bit 0), depth test (bit 1 off; 2-3: always, less,
equal, less or equal), polygon offset (4-5), stencil (bit 6; front ops and function from bits 8-19, back from 20-31
when bit 7 says two-sided).

Rust: `material.rs` in the `iw5zone` crate, checked against material.py by `tests/assets/readers_check.py`.
