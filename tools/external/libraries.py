"""The open-source libraries linked into the Store exes: the pinned upstream revision of each, what is copied into
external/, and how it is compiled; and the current releases the enhanced build uses instead (ENHANCED).
docs/external-libraries.md has the evidence for each version."""

# files: git pathspecs of the upstream tree that are copied (":!x" excludes)
# units: globs of the sources that are compiled; skip: the ones among them the exes can't contain
# compiled = False: the source needs headers that are not public (the reason is in the note)
LIBRARIES = [
    dict(name="zlib", version="1.1.4", dir="zlib-1.1.4", license="Zlib",
         url="https://github.com/madler/zlib", commit="a383133c4e7b93113cee912f213cf9502d785fa7",
         files=["README", "ChangeLog", "FAQ", "*.c", "*.h", "contrib/minizip/unzip.c", "contrib/minizip/unzip.h",
                "contrib/minizip/readme.txt", "contrib/minizip/ChangeLogUnzip", ":!example.c", ":!minigzip.c", ":!maketree.c"],
         units=["*.c", "contrib/minizip/unzip.c"], skip=["gzio.c"], includes=["zlib-1.1.4"], flags=["-DFASTEST"],
         note="two copies: zlib/ and the fast file reader's db_zlib/. unzip.c is minizip's, 0.15"),
    dict(name="libjpeg", version="6b", dir="libjpeg-6b", license="IJG",
         url="https://github.com/libjpeg-turbo/ijg", commit="5ead57a34a398aa798f35bd7a6abad19b2e453e2",
         files=["README", "change.log", "jc*.c", "jd*.c", "je*.c", "jf*.c", "ji*.c", "jq*.c", "ju*.c", "jmemmgr.c",
                "jmemnobs.c", "jmemansi.c", "j*.h", "jconfig.vc", "filelist.doc", "structure.doc", "libjpeg.doc",
                ":!jpegtran.c"],
         units=["j*.c"], skip=["jmemansi.c"], includes=["config/libjpeg"], flags=[], note=""),
    dict(name="speex", version="1.1.9", dir="speex-1.1.9", license="BSD-3-Clause",
         url="https://github.com/xiph/speex", commit="8fdd7e5c15a1fae86753b967e93a7ebd239ed0b5",
         files=["AUTHORS", "COPYING", "ChangeLog", "README", "README.win32", "include", "libspeex", "win32/config.h",
                "win32/libspeex", ":!libspeex/test*.c"],
         units=["libspeex/*.c"], skip=["libspeex/modes_noglobals.c", "libspeex/mdf.c", "libspeex/jitter.c", "libspeex/medfilter.c"],
         includes=["speex-1.1.9/include", "speex-1.1.9/win32"], flags=["-DHAVE_CONFIG_H"], note="voice chat"),
    dict(name="libtomcrypt", version="1.17", dir="libtomcrypt-1.17", license="public domain",
         url="https://github.com/libtom/libtomcrypt", commit="bbc52b9e1bf4b22ac4616e667b06d217c6ab004e",
         files=["LICENSE", "README", "changes", "src"],
         units=["src/**/*.c"], skip=["src/prngs/rng_get_bytes.c", "src/ciphers/aes/aes_tab.c", "src/ciphers/twofish/twofish_tab.c",
                                     "src/ciphers/safer/safer_tab.c", "src/hashes/sha2/sha224.c",
                                     "src/hashes/sha2/sha384.c", "src/hashes/whirl/whirltab.c", "src/prngs/sober128tab.c"],
         includes=["libtomcrypt-1.17/src/headers", "libtommath-0.41"],
         flags=["-DLTC_SOURCE", "-DLTM_DESC", "-DLTC_NO_ASM", "-DUSE_LTM", "-DARGTYPE=3", "-U__x86_64__",
                "-DLTC_NO_CIPHERS", "-DLTC_RIJNDAEL", "-DLTC_DES", "-DLTC_NO_HASHES", "-DLTC_SHA1", "-DLTC_SHA256", "-DLTC_MD5",
                "-DLTC_TIGER"], note="used by DemonWare's bdCrypto"),
    dict(name="libtommath", version="0.41", dir="libtommath-0.41", license="public domain",
         url="https://github.com/libtom/libtommath", commit="333aebc89409194a49d8c47628ed70bdfabfb648",
         files=["LICENSE", "changes.txt", "bn*.c", "*.h"], units=["bn*.c"], includes=[], flags=["-U__x86_64__", "-DMP_PREC=64"],
         note="big integers for LibTomCrypt"),
    dict(name="ode", version="0.5.0", dir="ode-0.5.0", license="BSD-3-Clause",
         url="https://github.com/odedevs/ode", commit="7bac210f051b3ffcfaf9a168db3d7c302f7a49a4",
         files=["LICENSE-BSD.TXT", "LICENSE.TXT", "README", "CHANGELOG", "configurator.c", "include/ode", "ode/src/*.cpp", "ode/src/*.c",
                "ode/src/*.h"],
         units=[f"ode/src/{n}.cpp" for n in (
             "collision_kernel", "collision_space", "collision_std", "collision_transform", "collision_util", "error", "joint", "lcp",
             "mass", "mat", "matrix", "memory", "misc", "obstack", "ode", "odemath", "quickstep", "rotation", "step", "stepfast",
             "util")] + ["ode/src/fast*.c"],
         includes=["config/ode", "ode-0.5.0/include"], flags=["-DdNODEBUG", "-include", "game_layout.h"], compiler="clang-msvc",
         note="the physics engine's solver, changed by the game: single precision, no trimesh library (collision_trimesh_box.cpp "
              "reads the game's own triangle lists)"),
    dict(name="libHttpClient", version="e169f59 (2024-03-05)", dir="libHttpClient", license="MIT",
         url="https://github.com/microsoft/libHttpClient", commit="e169f59ef655028167e6100f4be3a0b2f115cc85",
         files=["LICENSE.md", "NOTICE.txt", "README.md", "Include", "Source"], compiled=False,
         note="linked from Microsoft's GDK library. Needs the GDK's headers to compile"),
    dict(name="xbox-live-api", version="8744d20 (GDK 2406)", dir="xbox-live-api", license="MIT",
         url="https://github.com/microsoft/xbox-live-api", commit="8744d20a7545c57b4524e2aaee3a270ec49f9570",
         files=["LICENSE.md", "README.md", "Include", "Source"], compiled=False,
         note="nearest public revision: the exe has build 2024.03.20240404.1, which was never published. Needs the GDK's "
              "headers and XAL, which is not open source, to compile"),
    dict(name="rapidjson", version="bc90fbc (2023-08-02)", dir="rapidjson", license="MIT",
         url="https://github.com/jasonsandlin/rapidjson", commit="bc90fbc12e6ec4054571c9e5e2fd1c38588ffd49",
         files=["license.txt", "readme.md", "include"], compiled=False,
         note="header only; xbox-live-api's submodule at that revision"),
]


# Current releases, linked into the enhanced DLL by tools/build_recon.py --enhanced (docs/external-libraries.md). units are
# compiled as C with flags. Their globals are private to the DLL (never matched to the exe's by name).
ENHANCED = [
    dict(name="zlib (enhanced)", version="1.4", dir="zlib-1.4", license="Zlib",
         url="https://github.com/madler/zlib", commit="99623ef7097352da7993ba614161fd6a311e046e",
         files=["LICENSE", "README", "ChangeLog", "*.c", "*.h"],
         units=["adler32.c", "crc32.c", "deflate.c", "inffast.c", "inflate.c", "inftrees.c", "trees.c", "zutil.c"], includes=["zlib-1.4"],
         flags=["-DZ_PREFIX", "-DNO_GZIP", "-DZ_SOLO"],
         note="replaces the game's inflate and deflate (enhanced/zlib/)"),
    dict(name="libtomcrypt (enhanced)", version="1.18.2", dir="libtomcrypt-1.18.2", license="public domain",
         url="https://github.com/libtom/libtomcrypt", commit="7e7eb695d581782f04b24dc444cbfde86af59853",
         files=["LICENSE", "README.md", "changes", "src/headers", "src/pk/ecc", "src/pk/asn1/der", "src/math/ltm_desc.c",
                "src/math/multi.c", "src/misc/zeromem.c", "src/misc/crypt/crypt_ltc_mp_descriptor.c",
                "src/misc/crypt/crypt_prng_descriptor.c", "src/misc/crypt/crypt_prng_is_valid.c",
                "src/misc/crypt/crypt_register_prng.c"],
         units=["src/pk/ecc/ecc.c", "src/pk/ecc/ltc_*.c"] + [f"src/pk/ecc/ecc_{n}.c" for n in (
                    "export", "free", "get_size", "import", "make_key", "shared_secret", "sizes")] + [
                "src/pk/asn1/der/**/*.c", "src/math/*.c", "src/misc/**/*.c",
                "../config/libtom/ecc_current.c"],
         includes=["config/libtom", "libtomcrypt-1.18.2/src/headers", "libtommath-1.3.0"],
         flags=["-include", "options.h", "-DLTC_SOURCE"],
         note="key exchange between players (enhanced/DW/ecc.cpp)"),
    dict(name="libtommath (enhanced)", version="1.3.0", dir="libtommath-1.3.0", license="public domain",
         url="https://github.com/libtom/libtommath", commit="95d80fd8229d05dd6cb4ec88bc8d4f5377ff00ef",
         files=["LICENSE", "README.md", "changes.txt", "bn_*.c", "tommath*.h", ":!bn_s_mp_rand_platform.c",
                ":!bn_mp_fread.c", ":!bn_mp_fwrite.c"],
         units=["bn_*.c", "../config/libtom/random.c"], includes=["config/libtom", "libtommath-1.3.0"],
         flags=["-include", "options.h"], note="libtomcrypt's numbers"),
]
