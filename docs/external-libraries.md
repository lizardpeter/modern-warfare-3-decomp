# External libraries

The Store exes statically link a set of open-source libraries. Their published source is in `external/`, at the versions
the exes contain, so nobody has to decompile them. The method and tools follow black-ops-2-decomp; here each function is
also identified by name (`records/library.tsv`) and, where a test reaches it, run against that source.

| Library | Version | Licence | How the version is known |
|---|---|---|---|
| [zlib](../external/zlib-1.1.4) | 1.1.4, with minizip's `unzip.c` 0.15, changed by the game | Zlib | Its copyright strings; every function tested behaves as this source built with `FASTEST` |
| [libtomcrypt](../external/libtomcrypt-1.17) | 1.17 | public domain | The Xbox 360 PDB's library path (`libs/libtomcrypt-1.17`); every function tested behaves as this source |
| [libtommath](../external/libtommath-0.41) | 0.41 | public domain | The same (`libs/libtommath-0.41`) |
| [ode](../external/ode-0.5.0) | 0.5.0, changed by the game | BSD-3-Clause (its choice of two; LICENSE.TXT, the LGPL, comes along) | Line numbers in the Xbox 360 PDB; see below |
| [speex](../external/speex-1.1.9) | 1.1.9, changed by the game | BSD-3-Clause | Best fit of 1.1.7 to 1.1.9 when run side by side; see below |
| [libHttpClient](../external/libHttpClient) | e169f59 (2024-03-05) | MIT | Black Ops 2's Store exe has this one; the same log strings are here. Not checked further |
| [xbox-live-api](../external/xbox-live-api) | 8744d20 (GDK 2406) | MIT | As above: the nearest public revision, not exact |
| [rapidjson](../external/rapidjson) | bc90fbc (2023-08-02) | MIT | xbox-live-api's submodule at that revision; not checked against the exe |

Only multiplayer has Speex. Also there, but not in `external/`:

- **libjpeg 6b:** only its version string (`6b  27-Mar-1998`) and its message table (a 79-pointer table into the messages, with
  no code referring to it) are left, so nothing is linked that could be replaced or named. The JPEG reader that is used is
  stb_image's; the JPEG *writer* is the game's own `jpeg_encode` class (below).
- **stb_image:** version 1.29 (2010-08-16), as `mjpeg/stb_image.c`, changed so the picture comes out as brightness and color
  planes through a caller's texel callbacks (`stbi_jpeg_load_from_memory_swizzle`) and allocates from the caller's pool
  (`stbi_set_memglob`, `stb_malloc`). 1.29 isn't in nothings/stb (which starts at a later one); the match is by its own version
  string, and by its functions' line gaps in the Xbox 360 PDB matching a copy published in other projects. Its functions are in
  `records/library.tsv` and 21 of them run against that source (`tests/library/test_stb_image.py`).
- **The Motion-JPEG encoder** (`mjpeg/jpeg.cpp`, `jpeg_encode`): the game's own class, not a library. It writes the JPEG
  screenshots and the frames of the in-game video recorder. It is kept (not a library to replace); the enhanced reader reads
  back what it writes as a test.

The Xbox 360 reference also links libvpx, miniupnpc and libnatpmp. The Store exes show no trace of them: UPnP is
DemonWare's own `bdUPnP` there. No public source: DemonWare, Bink, XAL.

## How the game's copies were built

Found by running them beside the source until every difference had an explanation:

- **zlib:** `FASTEST` (level 1 whatever is asked, the short `longest_match`, here comparing 8 bytes at a time). `z_stream` has no
  `reserved` field, so it is 80 bytes, and `inflateInit2_` and `deflateInit2_` check for that. `zcalloc` takes memory from a
  caller's buffer when `opaque` points at one (`Zip_InitThreadMemory`), without checking that it fits (B0041). There are two
  inflates: `db_zlib/` (`140111640` on), for fast files, and `zlib/` (`14035B090` on), for zips and the network. The linker merged
  what was the same in both.
- **minizip's `unzip.c`:** fields are read whole through the game's file functions (`14026F010` open, `14026F040` read, `14026F060` seek),
  without looking whether the read came up short, and 16-bit ones as signed (B0051, B0052). Reading into a null buffer moves ahead. Three
  functions are added that Quake 3's copy also has: `unzReOpen`, `unzGetCurrentFileInfoPosition` and `unzSetCurrentFileInfoPosition`.
  Multiplayer's `unzOpenCurrentFile` has a second argument: whether the CRC is checked (textures of some kinds). Single player has no CRC
  check, and its reading state no fields for one.
- **libtomcrypt:** no argument checks (`ARGTYPE` 3); ciphers Rijndael and DES only, hashes SHA-1, SHA-256, MD5 and Tiger only (that
  sizes `hash_state` and `symmetric_key`, and so every structure around them). Fortuna is in multiplayer only.
- **libtommath:** 28-bit digits, `MP_PREC` 64 (upstream's is 32).
- **speex:** floating point. The narrowband decoder's state has three more floats after `pitch_gain_buf_idx` that follow the voice's
  level, and `nb_decoder_ctl` answers a request (900) that returns it as a percentage: the code is that of later Speex's
  `SPEEX_GET_ACTIVITY`, under another number. Nothing in the game asks: its only `speex_decoder_ctl` calls are `Decode_Init`'s, for
  the enhancer, the rate and the frame size.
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
| zlib, with `unzip.c` | 64 of 67 | 57 of 63 |
| libtomcrypt and libtommath | 253 of 255 | 244 of 246 |
| stb_image (JPEG) | 21 of 21 | not linked |
| ode | 113 of 155 | 114 of 157 |

Not `matches`, on purpose:

- **`unzReOpen`, `unzGetCurrentFileInfoPosition`, `unzSetCurrentFileInfoPosition`** aren't in the source; and single player's
  `unzOpenCurrentFile`, `unzReadCurrentFile` and `unzCloseCurrentFile` have another reading state than it. `tests/library/zips.py` checks
  what they do on whole archives, one of the game's own among them, against Python's `zipfile`.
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
| [minizip's zip reader](../external/minizip-1.4) | 0.15 | the one with zlib 1.4 | P0045 |
| [libtomcrypt](../external/libtomcrypt-1.18.2) | 1.17 | 1.18.2 | P0042, P0046 |
| [libtommath](../external/libtommath-1.3.0), under it | 0.41 | 1.3.0 | P0042, P0046 |
| [libjpeg-turbo](../external/libjpeg-turbo-3.2.2), instead of stb_image's JPEG reader | 1.29 | 3.2.2 | P0044 |
| [Opus](../external/opus-1.6.1), instead of Speex | 1.1.9 | 1.6.1 | P0043 |

**zlib (P0041).** Seven functions are all the game calls, and nothing outside them looks into a stream's state, so
`enhanced/zlib/zlib_current.cpp` replaces them together. `inflateInit_` is a jump to `inflateInit2_` too short to patch, and
stays the exe's.

**minizip (P0045).** `enhanced/zlib/unzip_current.cpp` replaces the thirteen functions the file system calls, together. In Black Ops 2
the file system's own use of a handle was judged to rule this out. Here every place outside `unzip.c` that touches a handle (all users of the
file table `14891DE80` and of an archive's handle, at `0x300`, were read) is one of these:

| Where | What it does |
|---|---|
| FS_FOpenFileRead (`1403031B0`) | keeps the pointers at `0x00` (file) and `0x80` (reading state), moves to the entry, copies `0x88` bytes of the handle onto the same handle, puts the pointers back; returns the entry's size at `0x48` |
| FS_Seek (`1403059B0`), FS_FileLength (`1403067A0`) | read the size at `0x48` |
| FS_LoadZipFile (`140304AF0`), FS_Read (`1403051A0`), FS_ReadFile (`1403069D0`), FS_FTell (`140304180`), FS_FCloseFile (`140303000`), FS_Shutdown (`140305BF0`) and FS_Restart (`140305670`) | only call the reader |

The copy that would need the old structure, a second handle made from the first, is in `unzReOpen`, which is replaced too. So the new handle
starts with `0x88` bytes in which only the size matters, and minizip's own state follows. Every handle has a file and buffers of its own and
nothing is shared, so files can be opened on several threads as before. An archive can be up to 4 GB (2 GB before). One thing is stricter: an
entry whose extra field is malformed ends the listing, where the original skipped over it.

FS_Seek moves ahead in a compressed file by reading into nothing. zlib 1.4 refuses that, so P0041 alone left the file where it was; the new
reader decompresses into a buffer it throws away.

One place gives a handle to something that isn't the reader, in the original and here alike: the list of recorded matches (`1400B8B00`,
`1400B8F70`, `1400B9050`) asks the C runtime for the length of the file behind a handle, which is wrong for a `.demo` inside an archive.

**libtomcrypt and libtommath (P0042, P0046).** 1.18.2 and 1.3.0 are the newest releases (libtommath 1.3.1 is only a release
candidate). In multiplayer nothing of the old versions runs any more, but for `ecc_import`, a jump to the replaced `ecc_import_ex`:

- **The key exchange** (P0042, `enhanced/DW/ecc.cpp`): five functions, with stricter checks of a peer's key. P0046 also replaces
  `bdECCKey::init`, which set up a Yarrow generator that nothing read since P0042: the last use of the old AES and generators.
- **The signature check of fast files** (P0046, `enhanced/libtomcrypt/tomcrypt_current.cpp`): `rsa_import`, `rsa_verify_hash_ex` and
  `rsa_free`. The game's own `DBX_AuthLoad_ValidateSignature` still calls them with its key, padding (PSS), salt length (8) and
  hash (SHA-256), and decides. 1.18.2 knows one looser padding that 1.17 doesn't, so any padding but PSS is refused.
- **Hashes** (P0046): SHA-256 for fast files, Tiger and MD5 for DemonWare, SHA-1 for the online memory hash. A state is no larger
  than the 0x70 bytes the game keeps for one.

Three functions in the exe still copy the old `ltm_desc` into the old `ltc_mp`; nothing reads it.

The tables of hashes, generators and big-number functions:

- The library's own are filled in when it is compiled (`external/config/libtom/tables.c`) and never written, so threads can't meet in them.
- The game's table of hashes stays, because `MemoryHashInfo` reads it directly. `register_hash` puts the current library's functions in
  it. The original looked for a free place and filled it with no lock, though zones load on a thread of their own (B0053); now each
  hash has a fixed place and its name is written last.

`external/config/libtom/` also holds the options (only what the game uses), the random numbers from `bcrypt.dll`, `ecc_current.c`
(the key exchange's checks, as in black-ops-2-decomp) and `sha256.c`. That one is upstream's file built without
`LTC_CLEAN_STACK`, which wipes the stack after every 64 bytes; the exe's copy doesn't wipe it either. Timed natively side by side on 0x2000-byte pieces, SHA-256 runs
at 295 to 345 MB/s against the exe's 280 to 315, and one signature check takes 0.11 ms against 0.19.

**libjpeg-turbo (P0044).** The JPEG pictures the menus download — other players' screenshots and their thumbnails, and the
message of the day — went through stb_image 1.29, which reads them into brightness and color planes for the menu texture. The
game calls it at two points, `stbi_jpeg_info_from_memory` (14021B560) and the game's own `stbi_jpeg_load_from_memory_swizzle`
(14021BE60); nothing else in the exe reads a JPEG. `enhanced/mjpeg/stb_image.cpp` replaces both at that boundary, keeping the
picture's size, the texel callbacks and the memory the caller gives, and reads with libjpeg-turbo 3.2.2 instead (plain C, no
SIMD: the pictures are small). `external/config/libjpeg-turbo-3.2.2/` has the options and `iw5_jpeg.c`, which drives the library
and makes every error — a truncated, oversized or hostile picture included — end in `setjmp`'s second return with the pool
freed and nothing shown. stb_image 1.29 trusts the file: a Huffman table with more than 256 codes overruns the stack and return
address (B0047), a picture wider than the texture is written outside it (B0048), and a file cut off after a marker loops for
ever (B0049); all three are fixed, and progressive and gray JPEGs, which 1.29 refuses, are read. The Motion-JPEG screenshot and
video *writer* stays the game's own `jpeg_encode` class, not a library; it is left alone, and the new reader reads back what it
writes as a test. The faithful build keeps stb_image.

**Opus (P0043).** Speex's own authors replaced it with Opus. The build is the float one for SSE2, without the neural `dnn/` parts;
its options are `external/config/opus/config.h`. `enhanced/groupvoice/voice_codec.cpp` is all that calls it. Eight of the game's
functions and three calls around it are replaced, since they assume Speex's rate, frames and packet sizes
([Voice chat](enhanced-build.md#voice-chat-p0043)). The packets are Opus's own, so voice works only between players on the
enhanced build. Speex stays in the exe, and is never called.

Not replaced, for good:

- **ODE:** the game's copy has structures and joints of its own that a newer one lacks, and moves things a little differently; see its
  section above.

Not replaced yet:

- **libHttpClient, xbox-live-api, rapidjson** serve Xbox Live and need parts of Microsoft's kit that aren't public.

A library function is called `lib_<library>_<name>` in the build (`tools/symbols.py`), `_2` for the second copy, so that names
like `add` can't be taken for the game's.

## Tools

- `tools/external/libraries.py`: each library's upstream commit, the files copied and the compile flags.
- `tools/external/vendor.py`: copies them. `--check` compares every file with upstream's git blob id (`external/manifest.tsv`). Never
  edit these files; build configuration goes in `external/config/`.
- `tools/match/file_order.py`: a reference file's functions beside the exe's, in the linker's order (docs/matching.md).
- `tools/external/identify.py`: suggests names, from constants, structure offsets, the call graph and the order of the files.
