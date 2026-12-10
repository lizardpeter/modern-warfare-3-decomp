# Single player (`iw5sp_ship`)

Single player's zones are read the way multiplayer's are (loader-translation.md and the reader docs), from single
player's own code: its own exe in the emulator as the ground truth, its own decompiled loaders translated to Python
and Rust, and every reader rule that comes from code checked to be the same code there. Every tool takes either exe
and picks the build by the exe's SHA-256 (target.toml; `stand_ins.build_of`, `rt::build_of` in Rust).

## The two builds' code, paired

`tools/match/parallel.py` walks two x64 builds side by side from a known pair of functions: both branches of every
conditional jump, jump targets and tail jumps, switch tables, with every instruction compared once its addresses
(call and jump targets, RIP-relative data, table bases) are abstracted. Equal instructions everywhere mean the same
code with only the addresses changed, and pair each abstracted address on one side with the other's.
`tools/assets/loaders/pair_builds.py` writes `analysis/iw5sp_ship/match/parallel.tsv` (CI checks it is up to date):

- From DB_LoadXFile (multiplayer 1400F4F30, single player 14008E700; both compare the file's magic with `IWff0100`
  and `IWffu100`), 394 of the functions walked are the same code. What differs:
  - the file layer (below);
  - the asset-name hash's seed in DB_LinkXAssetEntry, DB_FindXAssetHeader and their helpers (0x618ABD77 in
    multiplayer, 0x31EEA409 in single player): stand-ins in both engines (stand_ins.py);
  - SL_GetStringOfSize (a stand-in);
  - **Load_PathData** (1400FBEF0 / 1400955F0): after loading the base nodes, single player calls 140171410(&basenodes,
    nodes, nodeCount), which rebuilds each base node from its node: the origin (node +0x14), and the flags
    1 << type (node +0) with bit 20 set when bit 0 of node +4 is. The rest of the function is the same code but for
    one reordered loop increment, and the node tree loader it ends with (1401056D0 / 14009EDF0) is the same.
- The stand-ins' addresses in single player all come from these pairs (`stand_ins.for_build`), as do the reader
  functions' (READERS in pair_builds.py, each found as the one single-player function of its size with the same
  code): the IWI format mapping and wavelet decoder (whose three code tables are the same bytes), XAnimCalcParts and
  the root-motion functions the animation test runs.
- target.toml gives single player the same `commit_signatures` ranges at its addresses, plus 140171410, so its
  loaders decompile with every argument (the Ghidra workflow's CommitSignatures pass).

## The file layer: unsigned zones

Every single-player zone in the dump is `IWffu100`. Single player's DB_LoadXFile takes both magics, as
multiplayer's does, and passes `magic != IWffu100` to 14008E9C0, which clears the inflater's not-ready latch
(1404F89F0, -1 in the image) and calls 14008E500: for an unsigned zone, inflateInit on the bytes after the 0x15-byte
header, with no hash blocks. So the rest of the file is one zlib stream (`fastfile.read_zone` with build
`iw5sp_ship`; Rust `fastfile::read_zone_build`). Multiplayer refuses the same zones (1400F5230). An unsigned zone
has no hash chain, so the zones CI reads are pinned by SHA-256 (tests/assets/test_zones.py `SP_PINS`). Single
player's signed path is not checked, so the readers refuse a signed zone for single player.

## What is checked (CI)

| | how |
|---|---|
| zones load to their end | single player's exe in the emulator (`test_zones.py`): code_pre_gfx, code_post_gfx, ui, patch, sp_intro, so_ied_berlin (a Special Ops mission), berlin (a level: world, AI paths, vehicle track), every block filled to its size |
| the translation | `analysis/iw5sp_ship/assets/loaders_gen.{py,rs}`, from single player's pseudocode (`generate.py iw5sp_ship`): memory byte for byte as the exe leaves it (`test_translation.py`), the closures, generated Python and Rust page for page (`loaders_gen_check.py`), Load_PathData's extra step included |
| views | no layout mismatch (`test_views.py`), Rust equal to Python (`views_check.py`); the AI path tree's union is read as its loader reads it (layouts.md) |
| readers | images (with the 23 wavelet IWIs decoded as single player's 1401C11E0 decodes them), materials, models, animations (against single player's XAnimCalcParts in Unicorn), the Berlin map (853,934 world vertices, 13,269 static models, 6,295 entities, collision), sounds, tables, raw and script files; Rust equal to Python (`readers_check.py`); the exporter's glTF files (`test_export.py`) |

## Differences the readers carry

- **Entity keys**: single player's script tokens are numbered differently; tokens.py finds its ten field tables and
  scr_const initialiser (140155B60) in its pseudocode: 227 names (maps.md).
- **Archives**: single player loads every `main\*.iwd`, not only `iw_NN` below 37 and the numbered localized ones
  (images.md, `iwd.search_order`).
- **Startup zones**: code_pre_gfx, then code_post_gfx, ui, common, patch (1400813F0), none localized; levels have no
  `_load` zone (`export.py`).
- **No calling cards**: the card tables are multiplayer's.
- The view hands' `tag_view` rests apart from its bind pose here too (viewhands_delta, viewhands_juggernaut_ally,
  viewmodel_base_viewhands).

The Store dump's level zones: intro, ny_manhattan, ny_harbor, hijack, warlord, london, innocent, hamburg, payback,
paris_a, paris_b, paris_ac130, prague, prague_escape, castle, berlin, rescue_2, dubai, with sp_ and so_ zones beside
them (sp_payback, sp_warlord, so_ied_berlin, ...).
