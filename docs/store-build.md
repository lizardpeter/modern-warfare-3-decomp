# The Microsoft Store build (target)

Package `38985CA0.CallofDutyMW3PCMS` 2.0.3.0 (`MicrosoftGame.Config`), Store id 9NTL0QDWZ4FS, `build_num.txt`
20491254. The dump in `mw3/DUMP/` holds `iw5sp_ship.exe`, `iw5mp_ship.exe` (the config's multiplayer-protocol
executable), `gamelaunchhelper.exe`, `XCurl.dll`, `bink2w64.dll`, the zone files and the GDK assets.

## The exes

| | `iw5mp_ship` | `iw5sp_ship` |
|---|---|---|
| linked | 2024-10-31 16:53:34 | 2024-10-31 16:52:47 |
| linker | 14.29 (VS2019 16.11 toolset) | 14.29 |
| image base | 0x140000000, no relocations | same |
| entry | `14043B244` | `1403D6B30` |
| `.pdata` | 11,507 functions + 7,688 chained parts | |
| PDB (not shipped) | `C:\trees\iw5\game\pc\iw5mp_ship.pdb` age 72 | `...\iw5sp_ship.pdb` age 37 |

Both are plain PE files: normal section entropy, no packer, no Arxan, no Steam. They link the dynamic VS2019 CRT
(`MSVCP140`, `VCRUNTIME140`, `VCRUNTIME140_1`, the UCRT api sets), as BO2's and Ghosts' Store builds do. A `.xbld`
section is the GDK's build marker.

## Ghidra analysis

- **Chained `.pdata` parts are not functions.** The compiler separates cold and shrink-wrapped regions into chained
  entries (UNW_FLAG_CHAININFO), and a chained entry's parent can itself be chained (nested up to several levels:
  `140009FEF` → `140009FDE` → `140009F80`). `tools/inventory.py` resolves `part_of` to the root function;
  `ApplySymbols.java` creates functions only at the 11,507 roots and Ghidra joins the parts to them by flow.
- **Non-returning discovery is off.** Ghidra's "Non-Returning Functions - Discovered" marked `memcpy`, `memset`,
  `memmove`, `free`, `sqrtf`, `floor`, `__chkstk` and hundreds of game functions non-returning (one with 1,353
  callers ends in a plain `ret`), so every caller stopped at the first such call: 3,419 functions shorter than
  `.pdata`, a quarter of string references outside any function. Known non-returning functions still apply.
- Result: 10,369 of 11,507 functions are exactly their `.pdata` extent with chained parts (90%); 4 are larger
  (1 by more than 16 bytes); of the 1,134 smaller, all but 211 differ by alignment padding, and those checked are
  switch jump tables, which MSVC x64 places in `.text` after the function and Ghidra rightly keeps out of the body.
  14,220 functions in all, 0 decompile failures.

## Code layout

A source file's functions sit together, roughly in alphabetical order of name: `q_shared.cpp`'s run at
`14031A760`-`14031BDA0` goes `Com_sprintf`, `I_CleanChar`, `I_CleanStr`, `I_DrawStrlen`, `I_iscsym`, `I_isdigit`,
`I_isforfilename`, `I_islower`, `I_strcmp`, ... `Info_NextPair`, `Info_SetValueForKey`, ..., `Swap_Init`, `va`.
Functions inlined everywhere (`I_isupper`, `I_isalpha`, `I_isalnum`) or unused (`I_strupr`) are absent. So the gaps
between identified functions are where to look for the rest of a file, and reading decides (`semantic+differential`
in `records/names.tsv`); the position alone identifies nothing.

## Mouse input

The Xbox reference has the command side (`CL_MouseMove`, `CL_GetMouseMovementWithSensitivity`,
`CL_GetMouseMovement`) but no mouse layer: its `IN_ActivateMouse` is empty. The Store's PC layer is named from
black-ops-2-decomp's, which it matches function for function (`records/names.tsv`):

    IN_Frame 140336CD0 (IN_MouseMove inlined): GetCursorPos - last position
      -> CL_MouseEvent 1400C94E0: a menu has the keys -> UI_MouseEvent 1402FB1F0, cursor free
                                  else ClipCursor(window), mouseDx/mouseDy[mouseIndex] += dx, dy
      -> SetCursorPos(window centre) when CL_MouseEvent asks
    CreateCmd -> CL_MouseMove 1400C9640 -> CL_GetMouseMovementWithSensitivity 1400C90F0
      (CL_GetMouseMovement inlined: m_filter averages the two slots; then
       ((length / frame_msec) * cl_mouseAccel + sensitivity) * cgameFOVSensitivityScale)

So the faithful game turns by the Windows cursor's movement: Windows' pointer speed and acceleration apply, a
frame's movement is limited by the screen edge before the recentre, and the counts are read once per frame. That is
the point black-ops-2-decomp's P0002 replaces (raw input on a thread of its own), with P0003 (MW2019 sensitivity) in
`CL_MouseMove` and `CL_GetMouseMovementWithSensitivity`.

## What the port changed (from the imports and strings so far)

- **Renderer:** still **Direct3D 9** (`d3d9.dll`), unlike BO2's Store build (D3D11). Audio through `DSOUND` and
  `X3DAudio1_7`; video through `bink2w64.dll`.
- **Online:** `XCurl.dll` (the GDK's libcurl: easy and multi interfaces), `WINHTTP`, `CRYPT32` and `bcrypt` (hashes,
  symmetric keys, random). DemonWare is still compiled in: `bdNet`, `auth3.prod.demonware.net`,
  `lsg.2310.prod.demonware.net`, the `mw3-stun` and regional `stun` hosts.
- **Platform:** `XGameRuntime` (its error strings), the `xbox::services` C++ API (achievements manager and service
  classes in RTTI), app-state change notifications (`api-ms-win-core-psm-appnotify`).
- **Bink 2** in place of the Xbox 360's Bink 1.

- **Connection states renumbered:** the Store's `connstate_t` has one state fewer before `CA_LOADING` than the
  reference's (which has `CA_REQUESTING_MATCH_RULES` at 7). `CL_Input` (1400C9230) tests 9 where the reference tests
  `CA_ACTIVE` (10), and `CL_CreateNewCommands` (1400C8110) skips below 8 where the reference skips at 8 and below
  (`CA_PRIMED` is 9 there). `include/client_mp/client_mp.h` names the Store's values `STORE_CA_PRIMED` and
  `STORE_CA_ACTIVE`; which reference state was dropped isn't known yet.

Inventory every Store-only difference here as it is found: these are where `src/` follows the Store build rather
than the Xbox 360 reference.

## Projection and geometry math

The Store's `FinitePerspectiveMatrix` (`1403081A0`) uses the row-vector convention with clip
`w = z`. Its depth entries are `-zFar / (zNear - zFar)` and `zNear * zFar / (zNear - zFar)`,
mapping near to 0 and far to 1. The Xenon reference (`825DC1D0`) maps near to 1 and far to 0.
For an infinite far plane the Store (`140308290`) uses `2047/2048` (float bits `3F7FE000`) for
both projection scales and for the limiting depth, with `-zNear * 2047/2048` as the translation.
Xenon (`825DC318`) uses unscaled reciprocal tangents and depth `zNear / z`.

`140026030` is a three-component in-place normalization returning the original length.
`PerpendicularVector` tail-calls it at `140309E88`, where the Xenon function (`825D94B8`) inlines
normalization. The call-graph pair with `Vec3Cross` has the wrong signature. `Vec3Normalize` is
the descriptive name used for the Store helper.

## Physics body and world layout

The physics body IDs that the Xenon PDB declares as `int` hold pointers. In the Store build, for example,
`Phys_ObjGetPosition` (14024C720) passes the entire first argument through to `dBodyGetPosition`, and
`Phys_ObjGetSaveIndex` (14024C940) dereferences it at +0x20 for the world. The reconstruction uses
`dxBody *` for those IDs. The five worlds in `physGlob` (1448E0B00) have a stride of 0x14D70 in
`Phys_AddJitterRegion`. `Phys_GetWorldData` indexes the following array at 144948E30 with a stride of
0x130, eight bytes larger than the x64 prediction from the Xenon PDB. The fields through the vehicle
contact parameters still agree with the predicted offsets.

## Dvar layout and registration

The Store MP pool at `14895E330` contains 4096 entries of 0x60 bytes. Each stores a name, 32-bit flags,
a type byte and a modified byte before the current, latched and reset unions at +0x10, +0x20 and +0x30.
Its domain at +0x40 includes an aligned pointer at +0x48 for enums. The optional validation callback
occupies +0x50 and the hash chain continues at +0x58. The 1024 buckets start at `1489BE330`.
The description passed to registration has no slot in the Store entry.

The typed registration functions update the full 32-bit flag mask at TLS +0x28. Loading a save
still takes a 16-bit extra mask. The script-info loader supplies 0x10 and checks a bounded,
lowercased name against the Store table at `14056B170` unless the existing entry already has that flag.
The script loader and the regular loader share the reader at `140313820`.

`Dvar_RegisterColor` adds 0.001 before rounding the scaled components. For type 9 (RGB vectors)
`Dvar_ValueInDomain` uses the registered maximum, while `Dvar_ClampValueToDomain` clamps to [0, 1].
Vector copies preserve inactive lanes. Scalar copies can occupy the entire union. Numeric parsing
only defines its active lanes, so the re-registration tests supply deterministic parser output
when comparing full-width copies.

## Model layout and visible bounds

The Store model utilities confirm the loader's XModel layout in `tools/assets/store_types.h`.
`XModelGetLodInfo` (1403509E0) steps by 0x38 bytes, eight more per LOD than predicted from the Xenon
PDB. After the four LODs the contents, bone info and bounds are at +0x154, +0x158 and +0x164.
`DObjGetVisibleBounds` (140340B90) uses the bone info of the first model only and retains the empty
half-size of -131072 on all three axes if no bone contributes.

## Thread contexts and frame handoff

The 11 names at `1405686F0` identify the Store thread indices. The first five are Main, Backend,
Worker0, Worker1 and Server. The remaining six are Cinematic, Database, Stream, StreamPacket,
StatsWrite and MJPEG Thread. Each has one entry pointer, thread ID and handle. At startup,
`Sys_ThreadMain` installs four pointers per context through TLS +0x20. `Com_InitThreadData`
initializes slots 1 through 3 with strides 0x804, 0x100 and 0x10.

The Store creates the worker event (`144B91410`) in `Sys_InitCmdEvents` and the backend event
(`144B91418`) in `Sys_SpawnRenderThread`. The first is manual reset and the second auto reset.
`Sys_WakeRenderer` publishes the frame and signals both. `Sys_RendererSleep` atomically takes the
pointer. The renderer signals the worker event before decrementing the pending count.
The Vulkan entry for `Sys_FrontEndSleep` keeps its existing address-based name `sub_140288EE0`.
