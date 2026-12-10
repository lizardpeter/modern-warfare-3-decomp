# Asset layouts: what each loaded asset holds

`tools/assets/view.py` prints every asset of a zone as JSON with field names, from the memory the loaders filled:

    python3 tools/assets/view.py <iw5mp_ship.exe> <zone.ff> --emu [--type weapon] [--name iw5_m4_mp] [--depth N]

`--emu` takes that memory from the Store's own loaders in the emulator (tests/assets/zone_emu.py); without it, from
the translated loaders (tools/assets/loaders/load.py, once the decompile in docs/assets/loader-translation.md has
run). Either way the same layouts read it.

## Where the layouts come from

1. **The Xbox 360 PDB's types at predicted x64 offsets.** `tools/pdb/layout64.py` lays out every type of
   `analysis/iw5mp_xenon/pdb/types.h` again with 8-byte pointers (`analysis/iw5mp_xenon/pdb/layout_x64/`). Most asset
   types are the same declarations on both platforms, so this is most of the answer. One fix to it came out of this
   work: resymc prints an array of pointers to arrays (`T (*p[2])[2]`) as `T* p[2][2]`, which threw off WeaponDef at
   `originalAccuracyGraphKnots` and left everything after it unpredicted. With that fixed, WeaponCompleteDef and
   WeaponDef predict 0x120 and 0x9C0 bytes, exactly what the Store's loaders load.
2. **The Store's own layouts where the platforms differ** (`tools/assets/store_types.h`): renderer, sound and menu
   types that the Xbox 360 lays out around its own hardware or its four splitscreen players. Each is written from the
   iw5mp_ship loader that reads it (header size, where it follows each pointer, what count it multiplies), cited
   above the type. Field names are the 360's where the field exists there; a Store-only field is named for what the
   code does with it or for its position, and the comment says which.
3. **Unions and variable-length data** are read the way their loaders read them (`view.py` `SPECIAL`): a material's
   texture (image or water map by semantic), a shader argument (a literal for types 1 and 8), a technique's passes, a
   sound file (loaded or streamed), an effect element's visuals and extended definition (by element type), an
   animation's indices and delta tracks (by frame count and track size), a menu item's type data (by item type), an
   AI path tree node (two child trees for an axis of 0 or more, else its nodes; a child already loaded is a reference).

## How they are checked

While the loaders run, every allocating Load_Stream is recorded, and so is the 8-byte store of its address made just
before it: that store is the pointer field the allocation belongs to (`zone_emu.track_fields`, the same in
`load.py`). A view divides what was loaded for a field by the element size its layout gives; a remainder means the
layout is wrong, and the field is reported. An empty array's pointer is only where the stream was, so it lends
nothing to the next allocation there.

**Result:** every multiplayer zone views with no layout mismatch (the sweep in the last section).

## The Store's layouts (store_types.h)

| area | types | what differs from the 360 |
|---|---|---|
| materials | Material (0x80), MaterialInfo, MaterialTextureDef, MaterialTechniqueSet (0x1C8), MaterialTechnique, MaterialPass (0x28), MaterialShaderArgument | 54 techniques (the 360 has 37); no 360 vertex shader array, subMaterials or layer fields |
| images | GfxImage (0x28), GfxImageLoadDef | the texture is a load definition and its data (0x10 + resourceSize), not an inline D3D texture |
| models | XModel (0x1A0), XModelLodInfo (0x38), XModelCollSurf_s and XModelCollTri_s (0x30), XModelSurfs (0x30), XSurface (0x58) and its vertex info, rigid lists and collision trees | collision triangles; no inline D3D buffers. Vertices (0x20) go to block 6, indices to block 7 |
| sounds | LoadedSound (0x40), SoundFile (0x18), StreamedSound, SpeakerMap (0x40), XAUDIOCHANNELMAP (packed to 4) | WAVEFORMATEX-shaped loaded sounds; streamed sounds by directory and name |
| world | GfxWorld (0x3C8), GfxWorldDraw (0xA8), GfxWorldVertexData, GfxWorldVertexLayerData, GfxWorldDpvsStatic (0xA8), GfxStaticModelDrawInst (0x58), GfxPackedPlacement (0x34), GfxAabbTree (0x38), GfxBrushModel (0x3C), GfxSurfaceBounds (0x18) | no inline D3D buffers; full static model axes; one more surface count |
| collision | clipMap_t | the predicted layout, 0x20 bytes longer (STORE_SIZES) |
| effects | FxGlassDef (0x30), FxGlassPieceDynamics (0x30) | no mip radii; 8-byte physics handles |
| menus | menuDef_t (0xC8), windowDef_t (0xB0), menuData_t (0x120), itemDef_t (0x1F8), listBoxDef_s (0x1D8) | one of each per-player array where the 360 keeps four |

Everything else (weapons and attachments, animations, physics, techniques' shaders, vertex declarations, effects,
the collision map, paths, glass, lights, fonts, localized strings, raw files, scripts, string tables, structured
data, leaderboards, tracers, vehicles, add-on entities) is the predicted layout unchanged, checked the same way.

## Notes on reading the data

- **Pool sizes.** DB_GetXAssetTypeSize gives `weapon` 0x9C0 bytes: the pool entry's size (a WeaponDef's), not the
  header's. The header the loader reads is a WeaponCompleteDef (0x120, 1400FF6D0), whose `weapDef` points at the
  0x9C0-byte WeaponDef (1400FFEC0).
- **Script strings.** Fields such as XModel's `boneNames` hold script string indices: the loaders replace each zone
  index by the global one (140111490). In the emulator the stand-in numbers strings from 1 in the order they are
  added (`zone_emu.strings[i - 1]`).
- **Sound data** is copied by the game into its own buffer (1403597E0), so a LoadedSound's `data` points into the
  emulated heap, not into the zone's blocks.
- **Animations**: an animation with fewer than 256 frames keeps its indices as bytes, otherwise u16; a track of size
  0 holds one frame inline.

## Sweep

`python3 tests/assets/test_views.py <iw5mp_ship.exe> <zone dir> <zone ...>` views every asset-list entry of each zone
(nested assets with it) and fails on any layout mismatch or any read outside loaded memory. Run on all 43
multiplayer zones after the last layout change: **all pass, 37,151 assets, no mismatch.**

| zones | assets |
|---|---:|
| common_mp | 5,632 |
| localized_common_mp, localized_code_post_gfx_mp | 7,741, 7,997 |
| 16 maps | 743-1,075 each |
| 16 `_load` zones | 5 each |
| patch_mp, code_post_gfx_mp, ui_mp, localized_ui_mp, the other small ones | 1-778 |
