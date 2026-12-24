# External libraries

The Store exes statically link a set of open-source libraries. Their published source is in `external/`, at the versions
the exes contain, so nobody has to decompile them. The method and tools follow black-ops-2-decomp; here each function is
also identified by name (`records/library.tsv`) and, where a test reaches it, run against that source.

| Library | Version | Licence | How the version is known |
|---|---|---|---|
| [zlib](../external/zlib-1.1.4) | 1.1.4, with minizip's `unzip.c` 0.15 | Zlib | Its copyright strings; every function tested behaves as this source built with `FASTEST` |
| [libtomcrypt](../external/libtomcrypt-1.17) | 1.17 | public domain | The Xbox 360 PDB's library path (`libs/libtomcrypt-1.17`); every function tested behaves as this source |
| [libtommath](../external/libtommath-0.41) | 0.41 | public domain | The same (`libs/libtommath-0.41`) |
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
- **ODE:** `physics/ode/src/`, the physics engine's solver, a changed copy of a version not identified yet.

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

## Which functions are theirs

`records/library.tsv` has one row per identified function: the library, the file in it, the name, and the method, evidence and
confidence, as in `records/names.tsv`. The methods, strongest first:

- `structure`: its slot in one of LibTomCrypt's descriptor tables in the exe, which name 62 functions outright;
- `code` (single player): the same instructions as an identified multiplayer function, addresses apart (`tools/match/parallel.py`);
- `content`, `callee`: suggested by `tools/external/identify.py`, then checked;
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
| stb_image (JPEG) | 21 of 21 | not linked |

Not `matches`, on purpose:

- **unzip.c** (13 and 9 functions) reads through the game's file system; no test drives it yet.
- **`exptmod`** (`ltm_desc.c`): 1 of 5 states leaves another value in digits past the number's end. Libtommath 0.41 copies one digit
  too many out of an array it never set there (`bn_fast_s_mp_mul_digs.c`), so the source doesn't say what it should be.
- **`yarrow_done`** is never called.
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
| [libjpeg-turbo](../external/libjpeg-turbo-3.2.2), instead of stb_image's JPEG reader | 1.29 | 3.2.2 | P0044 |

**zlib (P0041).** Seven functions are all the game calls, and nothing outside them looks into a stream's state, so
`enhanced/zlib/zlib_current.cpp` replaces them together. `inflateInit_` is a jump to `inflateInit2_` too short to patch, and
stays the exe's.

**libtomcrypt and libtommath (P0042).** Five functions carry the key exchange (`enhanced/DW/ecc.cpp`). `external/config/libtom/`
holds the options (the P-224 curve and what it needs), the random numbers from `bcrypt.dll`, and `ecc_current.c`, which also
checks a peer's key more strictly. The same files as black-ops-2-decomp's. The exe's other uses stay on 1.17: the hashes and the RSA
signature check of fast files.

Not replaced yet:

- **Speex:** next, by Opus, as in Black Ops 2 (its P0102): voice capture and playback assume Speex's frames and rate.
- **unzip.c.**
- **libHttpClient, xbox-live-api, rapidjson** serve Xbox Live and need parts of Microsoft's kit that aren't public.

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

A library function is called `lib_<library>_<name>` in the build (`tools/symbols.py`), `_2` for the second copy, so that names
like `add` can't be taken for the game's.

## Tools

- `tools/external/libraries.py`: each library's upstream commit, the files copied and the compile flags.
- `tools/external/vendor.py`: copies them. `--check` compares every file with upstream's git blob id (`external/manifest.tsv`). Never
  edit these files; build configuration goes in `external/config/`.
- `tools/external/identify.py`: suggests names, from constants, structure offsets, the call graph and the order of the files.
