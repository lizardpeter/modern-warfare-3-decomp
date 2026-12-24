# Zones: the fastfile container and the zone header

Readers: `tools/assets/fastfile.py` (container) and `tools/assets/zone.py` (XFile and asset list). Ground truth:
`tests/assets/zone_emu.py`, the Store exe's own loaders run in Unicorn (docs/assets/loader-translation.md).
Measured on all 43 multiplayer zones in `mw3/DUMP/zone/english/`: the nine startup zones (`code_pre_gfx_mp`,
`code_post_gfx_mp`, `ui_mp`, `common_mp`, `patch_mp` and the four `localized_*`), `dlc1_ui_mp`, `dlc2_ui_mp`, the 16
maps and their 16 `_load` zones. Every address below is `iw5mp_ship` (Store 2.0.3.0).

## 1. File header

DB_LoadXFile (1400F4F30) reads 0x15 bytes with the plain reader (1400F5640):

| offset | size | field | rule and source |
|---:|---:|---|---|
| 0x00 | 8 | magic | `IWff0100` or `IWffu100` are compared; anything else: "Disc read error." (1400F51B0). `IWffu100` then fails in 1400F5230 with "file not supported": **the Store loads only signed zones**. |
| 0x08 | 4 | version | 1. Older: "Fastfile for zone '%s' is out of date (version %d, expecting %d)"; newer: "...is newer than client executable". |
| 0x0C | 1 | allowOnlineUpdate | read and not checked |
| 0x0D | 8 | FILETIME | when the zone was built (two u32 reads) |

Every uploaded zone is `IWff0100`, version 1.

## 2. The signed blocks

From 0x15 the file is read in 0x2000-byte pieces by DB_AuthLoad (1400F4AC0 with 1400F47A0); each piece is either
checked and dropped (a hash block) or checked and passed to inflate:

- **Header block** (the first piece, at 0x15), checked by 1400F47A0's first call:

  | offset | size | field |
  |---:|---:|---|
  | 0x000 | 8 | `IWffs100` |
  | 0x00C | 0x20 | SHA-256 of bytes 0x12C-0x1FD0 of this block (0x1EA4 bytes) |
  | 0x02C | 0x100 | RSA-2048 signature of that hash (1400F49D0: PSS with SHA-256 and 8 bytes of salt; the public key is the 0x10E-byte DER at 140477690) |
  | 0x12C | 0x20 | zone name; must equal the name being loaded, and byte 0x14B must be 0 |
  | 0x150 | ... | one SHA-256 per hash block, in order, up to 0x1FD0 |

- **Then groups**: a hash block (0x2000 bytes: 256 SHA-256s), checked against the header's next hash, then up to 256
  data pieces of 0x2000 bytes, each checked against its hash in that block. After the 256th data piece the next
  piece is the next hash block (1400F47A0 counts to 0x101).

`fastfile.py` checks the header hash and every piece's hash (not the RSA signature). The data pieces concatenated
are **one zlib stream** (zlib header, not raw deflate: 140112C20), inflated as one; bytes after its end in the last
piece are padding.

## 3. XFile

The first 0x2C bytes of the inflated data (DB_LoadXFile: `1400F54F0(&xfile, 0x2C)`):

| offset | field | rule |
|---:|---|---|
| 0x00 | `size` | bytes after the XFile; equals the inflated total minus 0x2C in every zone |
| 0x04 | `externalSize` | streamed data size (read, used for the load-progress estimate) |
| 0x08 | `blockSize[9]` | the size of each XBlock DB_AllocXBlocks (14010A8A0) allocates |

The Xbox 360 PDB names seven blocks (`XFILE_BLOCK_TEMP`, `PHYSICAL`, `RUNTIME`, `VIRTUAL`, `LARGE`, `CALLBACK`,
`SCRIPT`); the Store has nine and no names for them. What its code does with each: block 0 is rewound by every pop
(1401111B0), so it is temporary; block 2 is zero-filled, not read (Load_Stream 140111350); data written to blocks 6
and 7 is copied to the renderer's buffers when the zone memory has them (140111240, targets at XZoneMemory
+0x90/+0x98). Most data is in block 3.

**Measured:** on every zone the loaders fill each block to exactly its size, except the temp block, whose highest
byte written is always 0x20 below its size: the linker counts the 0x20-byte XAssetList in the temp block, and the
Store reads the list into a global instead (141206D70).

## 4. XAssetList (x64)

DB_LoadXFile reads 0x20 bytes (`1400F54F0(&DAT_141206D70, 0x20)`):

| offset | field |
|---:|---|
| 0x00 | `stringList.count` (u32, 4 bytes padding) |
| 0x08 | `stringList.strings` (8-byte pointer) |
| 0x10 | `assetCount` (u32, padding) |
| 0x18 | `assets` (pointer) |

There are no dependency names (T6 has them; IW5 does not). Pointers in the stream are 8 bytes: `-1`
(0xFFFFFFFFFFFFFFFF) means the data follows inline, `-2` inline and recorded for later references (140111130), 0 is
null, and anything else refers to data already loaded: `(block << 28 | offset) + 1` (1401112F0 and 140111320
resolve it). Then:

- the script-string pointers (`count` x 8 bytes) and, for each `-1`, a null-terminated string (Load_ScriptStringList
  1400FCA10; each goes to SL_GetString);
- the asset array, `assetCount` entries of 16 bytes: a u32 `XAssetType`, 4 bytes of padding, the 8-byte header
  pointer. There is no padding in the file before it: alignment (DB_AllocStreamPos, 140111070) moves the position in
  the block, not in the file.

An entry's header is a marker or a reference (patch_mp's three `menu` entries refer to menus loaded earlier in the
same zone). One exception: `code_post_gfx_mp`'s `snddriverglobals` entry holds a raw build-time address
(0x1825FA320). The Store MP exe has no loader for that type (below), so nothing reads it.

Each entry is loaded by Load_XAsset (140102120), which switches on the type to the type's `Load_<T>Ptr`.

## 5. Asset types

`g_assetNames` (140552380) has 46 names. DB_GetXAssetTypeSize (1400F4770, table 1405527D0) and DB_GetXAssetName
(1400F4750, table 1405524F0) give each type's header size and where its name is:

| # | type | header | # | type | header | # | type | header |
|---:|---|---:|---:|---|---:|---:|---|---:|
| 0 | physpreset | 0x50 | 16 | glass_map | 0x10 | 32 | impactfx | 0x10 |
| 1 | phys_collmap | 0x58 | 17 | aipaths | 0x58 | 33 | surfacefx | 0x10 |
| 2 | xanim | 0x88 | 18 | vehicle_track | 0x18 | 34 | aitype | - |
| 3 | xmodelsurfs | 0x30 | 19 | map_ents | 0xC0 | 35 | mptype | - |
| 4 | xmodel | 0x1A0 | 20 | fx_map | 0xB0 | 36 | character | - |
| 5 | material | 0x80 | 21 | gfx_map | 0x3C8 | 37 | xmodelalias | - |
| 6 | pixelshader | 0x20 | 22 | lightdef | 0x30 | 38 | rawfile | 0x18 |
| 7 | vertexshader | 0x20 | 23 | ui_map | - | 39 | scriptfile | 0x28 |
| 8 | vertexdecl | 0xB0 | 24 | font | 0x28 | 40 | stringtable | 0x18 |
| 9 | techset | 0x1C8 | 25 | menufile | 0x18 | 41 | leaderboarddef | 0x28 |
| 10 | image | 0x28 | 26 | menu | 0xC8 | 42 | structureddatadef | 0x18 |
| 11 | sound | 0x18 | 27 | localize | 0x10 | 43 | tracer | 0x78 |
| 12 | sndcurve | 0x90 | 28 | attachment | 0x108 | 44 | vehicle | 0x538 |
| 13 | loaded_sound | 0x40 | 29 | weapon | 0x9C0 | 45 | addon_map_ents | 0x68 |
| 14 | col_map_mp | 0x200 | 30 | snddriverglobals | - | | | |
| 15 | com_map | 0x18 | 31 | fx | 0x40 | | | |

`-`: no handler in iw5mp_ship (null in both tables); the MP exe cannot load the type. The name is the header's
first pointer for every type except `image` (+0x20) and `menu`/`localize` (+8).

## 6. What a zone holds

From the emulator on all 43 zones (`assets linked` counts every header linked, nested assets included):

| zone | assets linked | zone data |
|---|---:|---:|
| common_mp | 15,075 | 105.6 MB |
| localized_common_mp | 8,951 | 178.6 MB |
| localized_code_post_gfx_mp | 8,025 | 2.0 MB |
| a map (`mp_alpha` ... `mp_village`) | 6,003-10,921 | 103-186 MB |
| a map's `_load` zone | 10 | 2.4 KB |
| patch_mp | 1,648 | 7.4 MB |

A zone names assets it does not hold in two ways: an entry whose name starts with `,` (a reference: the game links
it to the asset of that name from another zone, 14010CF50), and sound aliases referred to by name (14030E870 ->
DB_FindXAssetHeader). The emulator records the second kind as `missing` (patch_mp: 797, common_mp: 2,252, a map: 5-36).
