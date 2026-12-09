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

## The translation (waiting on the decompile)

`tools/assets/loaders/` holds the compiler from black-ops-2-decomp (`compiler.py`, `c_model.py`, with its fixes:
`switch` with `default:` first, stack locals at their own offsets; `tests/assets/compiler_switch.py` passes) and an
MW3 `load.py` that runs DB_LoadXFile's tail the way the emulator does, with the same stand-ins.

What it translates (`stand_ins.TRANSLATED_*`): the loader range 1400F4000-140112000 (223 functions the emulator ran
there) and 14 functions outside it that the emulator measured the loaders running on all 43 zones (renderer
creation on its no-renderer path, the water map, the sound system's copy, wrappers of the C runtime, SL_GetString,
the sound alias by name). A call to anything else is an error naming the function.

**It cannot run on the published pseudocode yet.** That pseudocode was decompiled without committed signatures, and
the decompiler drops arguments still in a register: DB_PushStreamPos (1401111F0) is called with no block, the block
switch (140111240) with no target. Run on code_pre_gfx_mp it misreads the first asset. The same problem, and the
same fix, as in MW2019 and BO2:

- `tools/ghidra/CommitSignatures.java` commits the decompiler's own parameter and return types for the ranges in
  target.toml's `commit_signatures` (iw5mp_ship: the loader range and the 14 functions above), callees before
  callers, before `Decompile.java` runs;
- `Decompile.java` records the decompiler's type for every global a function touches and the element size of each
  pointer addition on a global; `publish.py` writes them as `// global` and `// ptradd` lines above each function;
- a manual run of `.github/workflows/ghidra.yml` with `reuse_project` decompiles again from the committed project in
  `analysis/iw5mp_ship/ghidra/` instead of analysing from scratch.

Next: that run (builds `iw5mp_ship`, `reuse_project` on), then `load.py` on every zone checked against the emulator
byte for byte (every block and the header pool), then the generated reader (Python, then Rust for Forge) as in
MW2019.
