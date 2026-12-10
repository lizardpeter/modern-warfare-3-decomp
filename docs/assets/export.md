# Exporting to ordinary files

`tools/assets/export.py` writes what the readers read (images.md, materials.md, models.md, animations.md, maps.md,
sounds.md, cards.md) as files any tool opens. It adds no rules of its own beyond the file formats': every value is
the reader's.

    python3 tools/assets/export.py <iw5mp_ship exe> <zone dir> <install folder or URL> --out DIR \
        [--map mp_seatown ...] [--only textures,models,materials,anims,maps,sounds,cards,tables,raw] [--dds]

The startup zones load first in the game's order (code_pre_gfx_mp … patch_mp; with single player's exe its own,
code_pre_gfx … patch: single-player.md), then each `--map` after its `_load` zone, so stubs resolve as in the
game. The install gives `main/*.iwd` (a folder, or the R2 dump's URL read by byte
ranges).

| What | Where | Format |
|---|---|---|
| Images (IWI and loaded: lightmaps, probes, built-ins) | `textures/<image>.png` (`.dds` with `--dds`) | RGBA PNG of the top level; DDS keeps every level and face |
| Materials | `materials/<material>.json` | the reader's record: techniques, passes, arguments, state, samplers, textures, constants |
| Models | `models/<model>.glb` | glTF 2.0: LOD 0, one primitive per surface, skeleton and skin, base colour from the colour map |
| Animations | `anims/<anim>.glb` and `.json` | glTF animation, a node per part, linear keys at the anim's frame rate; JSON is the reader's whole record (delta, notetracks, flags) |
| Maps | `maps/<map>/world.glb`, `world.json`, `static_models.json`, `entities.json`, `lights.json`, `collision.json` | the world surfaces as glTF (one primitive per material, lightmap UVs in `TEXCOORD_1`); the rest as the reader gives them |
| Loaded sounds, aliases | `sounds/<name>.wav`, `sounds/aliases.json` | PCM WAV; streamed sounds are files in the install already |
| Calling cards, emblems, nameplates | `cards/{titles,emblems,nameplates}/<id>.png`, `cards/cards.json` | PNG of each material's colour map; the table rows |
| String tables | `tables/<name>` | CSV |
| Raw and script files, localized strings | `raw/`, `scripts/` (+ `.bytecode`), `localize.json` | as stored, inflated |

## The glTF conventions

* Values stay the game's: inches, Z up. The scene's one root node turns Z up into glTF's Y up (−90° about X) and
  scales by 0.0254, so a model's or map's vertices, bones and keys are the readers' numbers unchanged.
* Faces: the game's front faces are clockwise (D3D9's default cull), glTF's counter-clockwise, so each triangle is
  written (a, c, b). `tests/assets/test_export.py` measures this against the stored vertex normals: 99.84% of the
  3,668,628 triangles of every model of code_post_gfx_mp, common_mp, patch_mp and mp_seatown and the Seatown world
  face their normals; the rest are the data's two-sided and hand-flipped faces (canopies, bins, glass piles).
  Some models store one constant normal for every vertex (weapon_mp7_iw5 and weapon_as50_iw5's main surface:
  bytes 127, 0, 127, 63 → [0, −1, 0]); those are the data's and are left out of the measure.
* Skeleton: a node per bone with the model's local quaternion and translation (the pose the game builds when no
  animation drives a bone), inverse bind matrices from `baseMat`, so a vertex rests where it is stored. In every
  model but the view hands the two poses agree; the view hands' `tag_view` (and the 64 bones below it) rest apart
  from their bind pose, as in the game (models.md).
* Weights: up to four per vertex, the heaviest first, renormalised (the game's own are at most four).
* Animations: the parts are nodes named for their bones; a model's skeleton takes them by name. Rotation keys are
  normalised quaternions; translation keys are the single-precision values of animations.md. Root motion (delta) is
  in the JSON, not the glTF.

Measured on startup plus mp_seatown: 4,417 textures, 1,996 materials, 1,966 models, 2,802 animations, 1,451 sounds,
512 titles, the Seatown map; `gltf.check` finds no structural problem in any of the 4,769 glTF files.
