# Images (textures)

Readers: `tools/assets/iwd.py` (the archives), `tools/assets/iwi.py` (the image files), `tools/assets/image.py`
(which source an image's pixels come from, the wavelet decoder, DDS/PNG/RGBA output). Checked by
`tests/assets/test_images.py`. Addresses are iw5mp_ship's.

## Where an image's pixels are

A GfxImage (0x28 bytes: Load_GfxImage 1400F82C0) is linked by the material that uses it, not listed in the zone's
asset list. Its `category` (+0xA) and its loaded data decide where the pixels are:

| source | which images | where |
|---|---|---|
| file | category 3: every ordinary texture | `images/<name>.iwi` in the archives (Image_LoadFromFile, 1401DCF90, opens `images/` + name + `.iwi`) |
| loaded | categories 1 and 2: the built-ins `$white`, `$black`, `$gray`, `$black_3d`, `$black_cube`, `$identitynormalmap`; a map's `*lightmap<n>_primary` (L8) and `_secondary` (A8R8G8B8), `*reflection_probe<n>` (A8R8G8B8 cube maps, every level) and `$outdoor` | in the zone: a GfxImageLoadDef (levelCount, flags, Direct3D 9 format, resourceSize, then the data) |
| stub | a name starting with `,` | the asset of that name another zone loaded (DB_LinkXAssetEntry); its file otherwise |

Load_GfxImage loads the GfxImageLoadDef into the temp block and calls Load_Texture's creation (1401DB500), whose
first act is to clear the image's texture pointer; with no renderer it then returns. The loaders run it through a
stand-in (`stand_ins.CREATE_TEXTURE`, load.py `_texture`, zone.rs `texture`) that keeps the data, by image name,
before running the translated function: `ZoneLoad.textures`. Measured: every category 3 image has resourceSize 0,
and every image with data is category 1 or 2.

Load_Texture uploads loaded data face by face (six for a cube map, mapType 5), each level largest first, each sized
by 1401DC0A0 (blocks of 4x4 for DXT, else width x height x depth x bytes per pixel).

## The archives (`main\*.iwd`)

Zip files. FS_AddIwdFilesForGameDirectory (multiplayer 140302670, single player 1402B7150) lists `main\*.iwd`,
blanks the `localized_` prefix to ten spaces and sorts (1403068A0 / 1402BAB10: english first between two localized
names, otherwise case-insensitive with `\` and `:` as `/`, so the localized archives sort first), and loads in that
order: a localized archive of a language the game knows (multiplayer: `localized_<language>_iwNN.iwd` with NN at
most that language's limit, english 11), any other archive (multiplayer: `iw_NN.iwd` with NN below 37; single
player: every one). A non-localized archive goes at the front of the search path, a localized one after the
non-localized ones at the front, and a lookup skips localized archives of another language (1402B7C40). So the
plain archives are searched first, the last loaded first, then the localized ones (`iwd.search_order`).

The reader first kept the localized archives in the one sort with the others, which put them first; one file is in
both kinds, `images/hint_health.iwi` (in `iw_01` and `localized_english_iw00`): the game reads `iw_01`'s.

Names match without regard to case. `iwd.Iwd` indexes them from a folder or the R2 URL (reading only central
directories and the files asked for); every entry is stored or deflated, and `read` checks size and CRC. Textures
are in `iw_00`-`iw_10` and `localized_english_iw00`: 23,894 IWIs.

## IWI version 8

Every rule is the Store's loader (iwi.py cites each): a 0x20-byte header (`IWi`, version 8, flags u32, format u8,
width/height/depth i16, four i32 sizes: the file's size with 0-3 top levels left out; the first must be the file's
size, "Image file corrupt."), then the levels smallest first, each level's faces in Direct3D cube face order. Flags:
2 one level only; `& 0x30000`: 0x10000 a cube map, 0x20000 a 3D image (none exist). Formats (1401DCD80):

| IWI | Direct3D 9 | layout |
|---|---|---|
| 1 ARGB32 | A8R8G8B8 | 4 bytes, B G R A |
| 2 RGB24 | X8R8G8B8 | 3 bytes in the file, B G R, expanded with 0xFF (1401DCA20) |
| 3 | A8L8 | 2 bytes |
| 4 | L8 | 1 byte |
| 5 | A8 | 1 byte |
| 6-10 | as 1-5 | wavelet-compressed (below) |
| 0xB, 0xC, 0xD | DXT1, DXT3, DXT5 | 8, 16, 16 bytes per 4x4 block |
| 0x17 | A32B32G32R32F | 16 bytes |
| 0x18 | R32F | 4 bytes |

Measured on the whole install (`test_images.py --all`): every file parses and its levels fill it exactly. ARGB32
354, RGB24 115, LA16 58, L8 31, DXT1 7,485, DXT3 897, DXT5 14,928, RGBA32F 3, wavelet 23, no R32F, no 3D image.

## The wavelet formats

1401DD130 decodes them level by level, smallest first, each face in turn, with 1401DD6A0 (one level) and 1401DD560
(one code): a level 1 pixel wide or high is raw bytes; every other level is predicted from the level below (after an
optional correction to it), each 2x2 block of each channel rebuilt from the predicted value and three differences
read with one of three code tables (4,096 entries of value and length, at 140493580, 14048B580, 14048F580; the
value -0x8000 escapes to a raw field), the colour channels' differences added to the first channel's.
`image.decode_wavelet` is that code; the test runs the exe's own 1401DD6A0 in Unicorn on the same data, state and
buffers, level by level and face by face, and requires the same bytes for all 23 wavelet IWIs.

## Output

`dds_bytes` writes a DDS with every level and face (Direct3D 9 header: FourCC for DXT, masks otherwise), `to_rgba`
one mip as RGBA8, `to_png` the top level. `python3 tools/assets/image.py <exe> <zone.ff> <install> --png DIR`.

Rust: `tools/assets/rust/iw5zone/src/iwd.rs` and `image.rs`, checked against these readers by
`tests/assets/readers_check.py`.
