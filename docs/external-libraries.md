# External libraries

The Store exes statically link a set of open-source libraries. Their published source is in `external/`, at the versions
the exes contain, so nobody has to decompile them. The method and tools follow black-ops-2-decomp; here each function is
also identified by name (`records/library.tsv`) and, where a test reaches it, run against that source.

| Library | Version | Licence | How the version is known |
|---|---|---|---|
| [zlib](../external/zlib-1.1.4) | 1.1.4, with minizip's `unzip.c` 0.15 | Zlib | Its copyright strings; every function tested behaves as this source built with `FASTEST` |
| [libtomcrypt](../external/libtomcrypt-1.17) | 1.17 | public domain | The Xbox 360 PDB's library path (`libs/libtomcrypt-1.17`); every function tested behaves as this source |
| [libtommath](../external/libtommath-0.41) | 0.41 | public domain | The same (`libs/libtommath-0.41`) |
| [ode](../external/ode-0.5.0) | 0.5.0, changed by the game | BSD-3-Clause (its choice of two; LICENSE.TXT, the LGPL, comes along) | Line numbers in the Xbox 360 PDB; see below |
| [speex](../external/speex-1.1.9) | 1.1.9, changed by the game | BSD-3-Clause | Best fit of 1.1.7 to 1.1.9 when run side by side; see below |
| [libHttpClient](../external/libHttpClient) | e169f59 (2024-03-05) | MIT | Black Ops 2's Store exe has this one; the same log strings are here. Not checked further |
| [xbox-live-api](../external/xbox-live-api) | 8744d20 (GDK 2406) | MIT | As above: the nearest public revision, not exact |
| [rapidjson](../external/rapidjson) | bc90fbc (2023-08-02) | MIT | xbox-live-api's submodule at that revision; not checked against the exe |

Only multiplayer has Speex. Also there, but not in `external/`:

- **libjpeg 6b:** only its version string and message table are left; no function refers to them, so nothing is linked that could
  be replaced or named. The JPEG reader that is used is stb_image's.
- **stb_image:** an early 1.x, as `mjpeg/stb_image.c`, changed to give brightness and color planes. Its functions are in
  `records/names.tsv`; no published revision that old is known.

The Xbox 360 reference also links libvpx, miniupnpc and libnatpmp. The Store exes show no trace of them: UPnP is
DemonWare's own `bdUPnP` there. No public source: DemonWare, Bink, XAL.

## How the game's copies were built

Found by running them beside the source until every difference had an explanation:

- **zlib:** `FASTEST` (level 1 whatever is asked, the short `longest_match`, here comparing 8 bytes at a time). `z_stream` has no
  `reserved` field, so it is 80 bytes, and `inflateInit2_` and `deflateInit2_` check for that. `zcalloc` takes memory from a
  caller's buffer when `opaque` points at one (`Zip_InitThreadMemory`), without checking that it fits (B0041). There are two
  inflates: `db_zlib/` (`140111640` on), for fast files, and `zlib/` (`14035B090` on), for zips and the network. The linker merged
  what was the same in both.
- **libtomcrypt:** no argument checks (`ARGTYPE` 3); ciphers Rijndael and DES only, hashes SHA-1, SHA-256, MD5 and Tiger only (that
  sizes `hash_state` and `symmetric_key`, and so every structure around them). Fortuna is in multiplayer only.
- **libtommath:** 28-bit digits, `MP_PREC` 64 (upstream's is 32).
- **speex:** floating point. The game added three floats to the narrowband decoder's state, after `pitch_gain_buf_idx`, that follow
  the voice's level, with requests of its own in `nb_decoder_ctl` to read them.
- **ode:** single precision, no assertions, without its trimesh library (`collision_trimesh_box.cpp` reads the game's own triangle
  lists). See the next section.

## ODE, the physics engine's solver

`physics/ode/src/` moves ragdolls, vehicles and loose objects. The collision shapes, the contacts and the vehicles around it
(`physics/*.cpp`) are the game's own.

**Which version.** The Xbox 360 PDB has the line of every function, so each upstream revision can be laid beside it: how many of
the reference's functions exist there, and how many neighbours lie the same number of lines apart. Both counts peak from
2004-05-29 to 2004-09-21 (327 of 427 names, 203 of the gaps) and fall from then on. `ode/odemath.h` narrows it: the PDB has
`dMULTIPLY0_333` at line 183 and `dMULTIPLY2_333` at 185, as upstream until 2004-06-19, when they moved to 201 and 203. The release in that window is
0.5.0 of 2004-05-29. The game carries three later fixes of upstream's: an angular motor's axis on the first body was overwritten with the
world's (2004-09-29), a joint's limits can be set in either order (2005-12-01), and a motor that stands still at its upper
limit pushes the right way (2006-07-10).

**What the game changed** (`external/config/ode/game_layout.h` has the structures, checked against the exe's own offsets):

- Bodies, joints and worlds are initialized in memory the game owns (`ODE_BodyInit`, `ODE_InitJoint`, `ODE_WorldInit`), from pools of
  504 bodies and 2,016 geometries (multiplayer), and up to 1,024 joints per world. Position to angular velocity lie together at a body's end.
- The joints' function tables are a type number and two switches (`jointGetInfo1`, `jointGetInfo2`). New joint types: orientation
  and path, for vehicles.
- Geometry classes are the box, the transform (with an offset of its own), the simple space and six user classes, which hold the
  game's shapes. Contacts have three floats per vector and surface flags instead of the two geometries. Pairs with a disabled
  body are skipped.
- The solver's core is rewritten: rows of 0x90 bytes at the end of the world, a second loop for a single body, another random order,
  no warm start and no `alloca`: an island has room for 14 bodies and 95 joints. An island of more joints is put to sleep; more
  bodies overrun the arrays (B0056).

**Which functions.** 155 of upstream's and 279 of the game's own functions around them are named in multiplayer, 157 and 283 in single
player. They came from the order of the code: the linker keeps a file's functions together, sorted by name, so the
reference's sorted list and the exe's code line up (`tools/match/file_order.py`, docs/matching.md). Each name then had to agree with
the call graph, and small functions were read. 408 of the single player functions are the same instructions as
multiplayer's.

**Is it the source?** `tests/library/test_ode.py` runs 113 of the 155 in multiplayer, and 114 of the 157 in single player, bit for
bit as upstream's source: all the vector, quaternion, matrix and mass functions, the box against box collider, the joints' limits and rows, the
integration of a body (`dxStepBody`), and the bodies' and spaces' bookkeeping. They run on random input and on every state that
a few small scenes bring up: boxes that fall on the ground, two boxes in contact, a jointed chain. The C runtime's `sinf`, `atan2f`
and so on are modelled, the same for both sides, so their last bits are Microsoft's and untested. The other 42:

- changed by the game, so there is nothing to compare: the solver's core (`SOR_LCP`, `compute_invM_JT`, `multiply_J`,
  `dxQuickStepper`, `dxProcessIslands`, `dWorldQuickStep`), the making and destroying of bodies, joints and geometries, the
  transform, the table of colliders, and the spaces' pairs (disabled bodies);
- the same but for a change: `ContactGetInfo2` writes everything upstream does and one field more; `amotorComputeGlobalAxes`,
  `dxJointLimitMotor::set` and `addLimot`, with the four functions that call them, have the three later fixes;
- not run: five functions of `collision_trimesh_box.cpp`. Upstream's need the OPCODE library's headers and keep their state in
  globals.

**Could the current release replace it?** No, and the enhanced build doesn't. ODE is alive (0.16.6 is the newest release), but:

- It has no place for what the game added, which the game's code reads and writes in ODE's own structures: contact flags, the
  orientation and path joints, one-sided rows, disabled bodies in collisions, worlds saved and stepped from saved states. The 279
  functions around it would have to be rewritten against other structures, for a library that then isn't upstream's any more.
- It moves things differently, if only a little. A hanging chain of five bodies and three sliding boxes, set up the same and
  stepped 60 times (a second): the current release ends up to 0.5 units from the game's solver, 0.5.0 itself up to 0.8, because each
  solves the rows in another random order and stops after ten rounds. Moving the start by 0.0001 moves the game's result by 0.0001,
  so this is the solver, not chance. What a tuned vehicle or a ragdoll in a corner does with that is unknown.
- Nothing would be gained that shows. What it adds is joint types, collision shapes and threading that the game doesn't call.

**Defects fixed upstream since.** The commits since 0.5.0 that name a fix in the files the game has were read for crashes, endless
loops, NaN and writes out of bounds. None is a defect of the game's copy: they concern code that isn't linked or that the game
replaced, or are in already. The one that came closest, boxes falling through triangles whose edge is almost parallel to the
box's (2006-10-30), didn't show in 20,000 such cases, and 6,000 random box and triangle collisions gave no NaN and no contact past
the limit. So P0047 stays unused. Fixes that only change how things move are left out on purpose: the game's solver, like
upstream's until 2013, shuffles friction rows in among the contact rows they depend on. B0056 is the game's own defect.

## Which functions are theirs

`records/library.tsv` has one row per identified function: the library, the file in it, the name, and the method, evidence and
confidence, as in `records/names.tsv`. The methods, strongest first:

- `structure`: its slot in one of LibTomCrypt's descriptor tables in the exe, which name 62 functions outright;
- `code` (single player): the same instructions as an identified multiplayer function, addresses apart (`tools/match/parallel.py`);
- `content`, `callee`: suggested by `tools/external/identify.py`, then checked;
- `file-order`: its place among its file's functions in the linker's order, with the calls (`+callee`, `+caller`) or a reading
  (`+semantic`) that confirm it;
- `string`: the only function in the exe, and the only one in the source, with a string of its log messages;
- `semantic`: read against the source.

libHttpClient and xbox-live-api are C++ from Microsoft's own build of them, so only functions with a string of their own are named:
a fraction of what is there.

## Tests

`tests/library/run.py` proves the C libraries function by function (`tests/library/replay.py` explains how): the exe's own code runs
whole streams, key exchanges and signatures in an emulator, and each time it enters an identified function, the source's version of
that function is run from the same registers and memory. Both must return the same value and leave the same memory. A function
that passes on every state it was seen in is `matches` in `records/functions.tsv`, with its source file in `external/` as `src`.

| | Multiplayer | Single player |
|---|---|---|
| zlib | 52 of 65 | 48 of 57 |
| libtomcrypt and libtommath | 253 of 255 | 244 of 246 |
| ode | 113 of 155 | 114 of 157 |

Not `matches`, on purpose:

- **unzip.c** (13 and 9 functions) reads through the game's file system; no test drives it yet.
- **`exptmod`** (`ltm_desc.c`): 1 of 5 states leaves another value in digits past the number's end. Libtommath 0.41 copies one digit
  too many out of an array it never set there (`bn_fast_s_mp_mul_digs.c`), so the source doesn't say what it should be.
- **`yarrow_done`** is never called.
- **ODE's** other 42 and 43 functions: see its section above.
- **Speex** is compiled with relaxed floating point, so it can't match bit for bit, and its decoder is changed. Of the functions a first
  test reached, 45 gave the source's results to within 1%. Named, not `matches`.

## Current releases in the enhanced build

The faithful build keeps the versions above. The enhanced build (multiplayer) replaces them, one library at a time, with the
current release (`ENHANCED` in `tools/external/libraries.py`), compiled into the enhanced DLL by `tools/build_recon.py`:

| Library | Original | Enhanced | Patch |
|---|---|---|---|
| [zlib](../external/zlib-1.4) | 1.1.4 | 1.4 | P0041 |
| [libtomcrypt](../external/libtomcrypt-1.18.2) (key exchange only) | 1.17 | 1.18.2 | P0042 |
| [libtommath](../external/libtommath-1.3.0), under it | 0.41 | 1.3.0 | P0042 |

**zlib (P0041).** Seven functions are all the game calls, and nothing outside them looks into a stream's state, so
`enhanced/zlib/zlib_current.cpp` replaces them together. `inflateInit_` is a jump to `inflateInit2_` too short to patch, and
stays the exe's.

**libtomcrypt and libtommath (P0042).** Five functions carry the key exchange (`enhanced/DW/ecc.cpp`). `external/config/libtom/`
holds the options (the P-224 curve and what it needs), the random numbers from `bcrypt.dll`, and `ecc_current.c`, which also
checks a peer's key more strictly. The same files as black-ops-2-decomp's. The exe's other uses stay on 1.17: the hashes and the RSA
signature check of fast files.

Not replaced, for good:

- **ODE:** the game's copy has structures and joints of its own that a newer one lacks, and moves things a little differently; see its
  section above.

Not replaced yet:

- **Speex:** next, by Opus, as in Black Ops 2 (its P0102): voice capture and playback assume Speex's frames and rate.
- **stb_image's JPEG reader** (libjpeg-turbo in Black Ops 2) and **unzip.c**.
- **libHttpClient, xbox-live-api, rapidjson** serve Xbox Live and need parts of Microsoft's kit that aren't public.

A library function is called `lib_<library>_<name>` in the build (`tools/symbols.py`), `_2` for the second copy, so that names
like `add` can't be taken for the game's.

## Tools

- `tools/external/libraries.py`: each library's upstream commit, the files copied and the compile flags.
- `tools/external/vendor.py`: copies them. `--check` compares every file with upstream's git blob id (`external/manifest.tsv`). Never
  edit these files; build configuration goes in `external/config/`.
- `tools/match/file_order.py`: a reference file's functions beside the exe's, in the linker's order (docs/matching.md).
- `tools/external/identify.py`: suggests names, from constants, structure offsets, the call graph and the order of the files.
