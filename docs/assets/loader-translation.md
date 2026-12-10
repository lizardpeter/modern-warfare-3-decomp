# Reading zones with the Store's own loaders

A zone has no index: an asset's data is wherever the loaders before it left the stream, so a reader that works
from the original files alone has to load every asset type that can come before the one it wants, exactly as the
game does. The loaders are machine-generated and regular, so, as in `lizardpeter/modern-warfare-2019-decomp` and
`lizardpeter/black-ops-2-decomp` (whose `docs/assets/loader-translation.md` have the method in full), they are
translated mechanically from Ghidra's decompiled C, and the result is checked against the game's own code.

Two engines, one set of stand-ins (`tools/assets/loaders/stand_ins.py`):

| | what runs the loaders | needs | for |
|---|---|---|---|
| `tests/assets/zone_emu.py` | the Store exe's machine code, in Unicorn | `iw5mp_ship.exe` | the ground truth |
| `tools/assets/loaders/load.py` | the decompiled C, compiled to Python by `compiler.py` | the pseudocode (and, until the generator, the exe image for two tables) | readers that work from the zones alone (Forge) |

## The emulator (done)

`zone_emu.py <iw5mp_ship.exe> <zone.ff>` runs the tail of DB_LoadXFile (1400F4F30) from the XAssetList on:
Load_ScriptStringList (1400FCA10), Load_XAsset (140102120) for each entry, and everything they call. Only these are
Python:

- **DB_LoadXFileData** (1400F54F0): the next bytes of the inflated zone (the file layer below it, ReadFileEx through a
  256 KB double buffer, the signed-block check and inflate, is `tools/assets/fastfile.py`).
- **DB_LinkXAssetEntry** (14010CF50): the asset database. Copies the header (size from the game's own
  DB_GetXAssetTypeSize) into a pool, returns an entry whose +8 is the copy.
- **DB_FindXAssetHeader** (14010BEF0): lookup by name, for sound aliases a zone names (14030E870): the header linked
  earlier in the same load, else null, recorded as missing.
- **SL_GetStringOfSize** (140295990): 1-based script string indices in the order they are added.
- **Sys_TempPriorityAtLeastNormalBegin/End** (1402898D0, 140289910): thread priority only, around the database lock.
- The C runtime functions the loaders call, with their standard meaning: `memset`, `memcpy`, `memmove`, `strstr`,
  `strlen`, `tolower`, and `malloc`/`free` on an emulated heap (the sound system copies loaded sound data into a
  malloc'd buffer: 1403597E0 -> 14030D4E0).
- Two dvars get values, since the code reads them before anything else: **r_loadForRenderer** false (registered at
  1401D7B1F, "Set to false to disable dx allocations (for dedicated server mode)"): every renderer-creation function
  the loaders call takes its no-renderer path and writes a null handle, as on a dedicated server, from the same zone
  data; **r_picmip_water** 0, its default (1401D77A0, "Picmip level of water maps."): 140209180 shrinks a material's
  water map by that many levels while it loads.

A call into anything else that is not the game's code (an import) stops the run with its name and call chain.

**Result: all 43 multiplayer zones load with the Store's own code to exactly the end of their data, and fill every
block to exactly the size their XFile gives** (the temp block to 0x20 less: docs/assets/zones.md 3). About 20 s for
a map. `--coverage` writes the basic blocks the code ran.

Two maps (`mp_bravo`, `mp_underground`) first stopped in 140209180 reading an unmapped dvar: their materials have
water maps (texture semantic 11), which nothing else in the zones uses. That is how r_picmip_water was found.

## The translation

`tools/assets/loaders/` holds the compiler from black-ops-2-decomp (`compiler.py`, `c_model.py`, unchanged; with its
fixes: `switch` with `default:` first, stack locals at their own offsets; `tests/assets/compiler_switch.py` passes)
and an MW3 `load.py` that runs DB_LoadXFile's tail the way the emulator does, with the same stand-ins and the same
memory layout (stand_ins.py: the dvars at `DVAR_AT`, linked headers from `LINK_POOL`, the heap at `HEAP`), so the two
engines' memory compares byte for byte.

What it translates (`stand_ins.TRANSLATED_*`): the loader range 1400F4000-140112000 and the 14 functions outside it
that the emulator measured the loaders running on all 43 zones (renderer creation on its no-renderer path, the water
map, the sound system's copy, wrappers of the C runtime, SL_GetString, the sound alias by name). A call to anything
else is an error naming the function. Imports called by name: `malloc`/`free` (the heap), `strstr`, `strlen`,
`tolower`, and as no-ops `Sleep` and Ghidra's `LOCK`/`UNLOCK` brackets around atomic instructions (the asset
database's counter in the link wrappers).

### The decompile it needs

The first published pseudocode had no committed signatures, and the decompiler dropped arguments still in a register
(DB_PushStreamPos called with no block). As in MW2019 and BO2:

- `tools/ghidra/CommitSignatures.java` commits the decompiler's own parameter and return types for the ranges in
  target.toml's `commit_signatures`, callees before callers, before `Decompile.java` runs;
- `Decompile.java` records the decompiler's type for every global a function touches and the element size of each
  pointer addition on a global; `publish.py` writes them as `// global` and `// ptradd` lines;
- `.github/workflows/ghidra.yml` with `reuse_project` decompiles again from the committed project.

**One more fix, new in this repo: returns only the callers show.** DB_AllocStreamPos (140111070) ends
`mov [pos], rax; ret`: the decompiler gives it a void prototype, and the 1,277 loader calls that use the new position
read it as `extraout_RAX`, which nothing can follow. CommitSignatures now traces every `extraout_RAX/EAX/AX/AL` read
in the ranges to its call (the INDIRECT's effect op) and gives the callee a return of that size, kept in later
passes. Three passes: 45 returns found in the first, 1 more in the second (DB_LoadXFile's wrapper 1400F5890, whose
callee's return only then shows), none in the third.

### Result

**The translated loaders leave memory exactly as the Store's own code does.** `tests/assets/test_translation.py`
loads each zone both ways and compares every block byte for byte (all but the temp block, which is reused), every
linked header and its type, the heap, the script strings and the names asked of other zones. **All 43 multiplayer
zones match** (CI checks five of them on every push).

## The generated readers: Python, and Rust for Forge

As in BO2 (and MW2019 before it), the same typed reading of the C is also written out once as source, with
black-ops-2-decomp's generators; only the roots and stand-ins are IW5's.

- `tools/assets/loaders/generate.py` writes **analysis/iw5mp_ship/assets/loaders_gen.py**: the 254 functions
  reachable from what load.py calls (DB_InitStreams, the stream stack, Load_Stream, the asset array's position,
  Load_ScriptStringList, Load_XAsset), none left untranslated. `load.py` uses it by default
  (`ZoneLoad(..., generated=False)` keeps the closures).
- `tools/assets/loaders/generate_rust.py` writes **analysis/iw5mp_ship/assets/loaders_gen.rs**, the same functions as
  Rust, value for value the same as the Python, with stand_ins.py's addresses and the asset type names as constants.
  **`tools/assets/rust/iw5zone`** is the hand-written rest, the crate the Forge importer copies with the generated
  file: `fastfile.rs` (the signed container, with every SHA-256 checked; fastfile.py), `pe.rs` and `rt.rs` (from
  t6zone; the watched stores limited to zone data as load.py's), and `zone.rs` (load.py: DB_LoadXFile's tail and
  every stand-in, with the asset list, linked headers, script strings, missing names, allocations and the
  loader-measured field sizes). `iw5zone <exe> <zone.ff>` loads one zone.

`tests/assets/loaders_gen_check.py` (CI) loads each zone with the closures, the generated Python and the Rust reader,
and requires the same bytes read, assets, linked headers, heap, script strings, field sizes, allocations and missing
names (Python), and the same CRC-32 of every 64 KiB memory page the load touched (all three). It also fails if the
committed generated files are not what the generators write now. On the five CI zones every page agrees; mp_seatown
(139 MB of zone data, 9,176 headers) takes 25 s with the closures, 12.5 s generated, 1.5 s in Rust.

## The views in Rust

So Forge reads named fields without Python, the crate also has the views:

- `tools/assets/generate_layouts_rust.py` writes `analysis/iw5mp_ship/assets/layouts_gen.rs` from `layout.py` (the
  Xbox 360 PDB's types at the Store's x64 offsets, with `store_types.h`): 305 structs and 619 types, each field with
  its offset, type and bit range.
- `view.rs` is `view.py` line for line: element counts from the loader-measured field sizes, asset references,
  `ref`/`blob`/described arrays, and the same special readers (MaterialTechnique, MaterialShaderArgument,
  MaterialTextureDef, SoundFile, XAnimParts with its delta tracks, FxElemDef, itemDef_t), each citing the loader it
  follows. `iw5zone view <exe> <zone.ff> [--type T] [--name N]` prints every asset as JSON, one per line.

`tests/assets/views_check.py` (CI) views every asset of each zone with `view.py` (on the generated Python reader)
and with `iw5zone view`, and requires the same JSON and no layout mismatch; it also fails if `layouts_gen.rs` is not
what the generator writes now. All 2,354 assets of the five CI zones agree.

## The readers on top

The views give every field; the readers turn them into what an importer uses, each rule from the Store's code and
each checked (CI job `assets`): images (docs/assets/images.md), materials (materials.md), models (models.md),
animations (animations.md), maps (maps.md), sounds, string tables and raw files (sounds.md), calling cards and
emblems (cards.md). `tools/assets/export.py` writes them all as ordinary files: PNG/DDS, glTF, WAV, CSV, JSON
(export.md).

The readers are in Rust too, in the same crate (`iw5zone`): `iwd.rs` (archives, from a folder or any byte-range
`Source`), `image.rs` (IWI, the wavelet decoder, loaded data, DDS), `material.rs`, `xmodel.rs`, `xanim.rs` (with
`sample` and `sample_delta`), `mapdata.rs`, `misc.rs` (sounds, string tables, raw and script files, localized
strings, cards). `iw5zone read <kind> <exe> <zone.ff>... [--install DIR|URL]` prints what each reads as JSON lines,
and `tests/assets/readers_check.py` (CI) requires the same values as the Python readers: every model, material and
animation (with its samples) of common_mp and mp_seatown, the map, the images (and the 23 wavelet IWIs), the
sounds, tables and raw files, the cards.

## Single player

`iw5sp_ship` reads its own zones the same way, from its own code: docs/assets/single-player.md.
