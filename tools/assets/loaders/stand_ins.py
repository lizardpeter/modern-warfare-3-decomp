"""Addresses and Python stand-ins shared by tests/assets/zone_emu.py (the Store exe's loaders in Unicorn) and the
translated loaders. Every address is iw5mp_ship (Store 2.0.3.0); docs/assets/loader-translation.md says how each
was identified.

Only the functions below are not the game's own code when a zone is loaded:

- READ, DB_LoadXFileData (1400F54F0): copies the next bytes of the inflated zone (the file layer: ReadFileEx through
  a 256 KB double buffer, the signed-block check and inflate; tools/assets/fastfile.py does that part).
- LINK_ASSET, DB_LinkXAssetEntry (14010CF50): the game's asset database. The stand-in copies the header (the
  game's own DB_GetXAssetTypeSize decides the size) into a pool and returns an entry whose +8 is the copy, as the
  game's does for a new asset. Its per-type post-load callbacks (table at 1418FDBC0, empty until the renderer and
  sound systems register them) are not run.
- SL_GET_STRING, SL_GetStringOfSize (140295990): the script string table; returns 1-based indices in the order the
  strings are added.
- FIND_ASSET, DB_FindXAssetHeader (14010BEF0): the asset database's lookup by name, for references a zone makes by
  name (sound aliases: 14030E870). The stand-in returns the header of the asset of that type and name linked
  earlier in the same load, else null, and records the name as missing (another zone holds it).
- SKIPPED: functions that only change the calling thread's priority around the asset database lock
  (Sys_TempPriorityAtLeastNormalBegin/End: GetCurrentThread, GetThreadPriority, SetThreadPriority).

Two dvars are given values. One because the renderer-creation functions the loaders call read it before anything else:
r_loadForRenderer (registered at 1401D7B1F, default true; "Set to false to disable dx allocations (for dedicated
server mode)"). With it false each takes its no-renderer path and writes null handles, as a dedicated server does;
the zone data they are given is the same. r_picmip_water (registered at 1401D77A0, "Picmip level of water maps.")
is read while a material's water map is loaded (140209180 shrinks it by that many levels); it is given its default,
0, so water maps stay as the zone stores them.
"""

IMAGE = 0x140000000

# stream and asset-list globals and functions (DB_LoadXFile 1400F4F30)
READ = 0x1400F54F0                     # DB_LoadXFileData(void *dst, int size, int)
LINK_ASSET = 0x14010CF50               # DB_LinkXAssetEntry(XAssetType, XAssetHeader *) -> XAssetEntry *
SL_GET_STRING = 0x140295990            # SL_GetStringOfSize(const char *, int user, int len, int type) -> index
INIT_STREAMS = 0x1401110A0             # DB_InitStreams(XZoneMemory *)
PUSH_STREAM = 0x1401111F0              # DB_PushStreamPos(int block)
POP_STREAM = 0x1401111B0               # DB_PopStreamPos()
LOAD_STREAM = 0x140111350              # Load_Stream(bool atStreamStart, void *ptr, int size)
ALLOC_STREAM_POS_8 = 0x1400F5890       # DB_LoadXFile's position for the asset array (a DB_AllocStreamPos wrapper)
LOAD_SCRIPT_STRING_LIST = 0x1400FCA10  # Load_ScriptStringList(bool)
LOAD_XASSET = 0x140102120              # Load_XAsset(bool)
# Load_Texture's texture creation (GfxImageLoadDef **, GfxImage *), called by Load_GfxImage (1400F88C0) with the
# image's loaded data in the temp block. The loaders call it through a stand-in that records that data (the bytes
# the renderer would create the texture from: 0x10 bytes, then resourceSize bytes) and then runs the translated
# function, whose no-renderer path clears the pointer. Only built-in images ($white...) carry data: every other
# image has resourceSize 0 and is read from images/<name>.iwi (docs/assets/images.md).
CREATE_TEXTURE = 0x1401DB500
FIND_ASSET = 0x14010BEF0               # DB_FindXAssetHeader(XAssetType, const char *name, int) -> XAssetHeader
GET_ASSET_NAME = 0x1400F4750           # DB_GetXAssetName(const XAsset *)
GET_ASSET_SIZE = 0x1400F4770           # DB_GetXAssetTypeSize(XAssetType)
G_ASSET_LIST = 0x141287158             # XAssetList * (DB_LoadXFile reads the list into 141206D70)
G_SCRIPT_STRING_LIST = 0x1412880A0     # varScriptStringList
G_VAR_XASSET = 0x1412870A8             # varXAsset
G_BLOCK_POS = 0x1418FDD30              # the nine blocks' stream positions (DB_InitStreams)
G_STREAM_POS = 0x1418FDD88             # the current stream position
G_STREAM_BLOCK = 0x1418FDD78           # the current block
ASSET_LIST = 0x141206D70               # where DB_LoadXFile keeps the XAssetList
XASSETLIST_SIZE = 0x20

# What the translation runs as decompiled C (tools/assets/loaders/load.py): the generated loaders and the stream and
# asset-list code around them (1400F4000-140112000), and the functions outside that range the emulated loaders were
# measured to run (zone_emu.py --coverage on every MP zone; the C runtime thunks are called by name instead).
TRANSLATED_RANGES = [(0x1400F4000, 0x140112000)]
TRANSLATED_OUTSIDE = {
    0x14001DC20,   # an empty function
    0x1401C1EE0,   # Load_VertexBuffer's buffer creation: no-renderer path (r_loadForRenderer)
    0x1401DB500,   # the texture creation for an image's loaded data: no-renderer path
    0x1401E6210,   # pixel shader creation: no-renderer path
    0x1401E6320,   # vertex shader creation: no-renderer path
    0x140202610,   # vertex declaration creation: no-renderer path
    0x140209180,   # a material's water map, shrunk by r_picmip_water (0: unchanged)
    0x140260250,   # stores a pointer (*p = v)
    0x140295320,   # SL_GetString: strlen, then SL_GetStringOfSize (a stand-in)
    0x14030D4E0,   # the sound system's allocation: malloc, then memset
    0x14030E340,   # memset wrapper
    0x14030E3D0,   # memcpy wrapper
    0x14030E870,   # a sound alias by name: Load_XString, then DB_FindXAssetHeader (a stand-in)
    0x1403597E0,   # loaded sound data copied to the sound system's own buffer
}

# Imports called by name that do nothing in one thread, as in black-ops-2-decomp: the lock-prefix brackets Ghidra
# prints (LOCK/UNLOCK, around the asset database's counter in the link wrappers such as 140110250) and the waits
# around them (Sleep, never reached: the zone-loading flag it waits on is clear).
NO_OPS = ('Sleep', 'LOCK', 'UNLOCK')

SKIPPED = {
    0x1402898D0: "Sys_TempPriorityAtLeastNormalBegin: thread priority only",
    0x140289910: "Sys_TempPriorityEnd: thread priority only",
}
# dvar_t *: the current value is at +0x10
DVARS = {
    0x14442ECA0: ("r_loadForRenderer", False),
    0x14442EC00: ("r_picmip_water", 0),     # its default (registered at 1401D77A0): water maps kept at full size
}

# emulator memory (outside the image)
STUB = 0x10000000          # import stubs, 16 bytes each
STACK = 0x20000000
TEB = 0x21000000
TLS = 0x21100000
RET = 0x1000               # return address of an outer call (unmapped page: emu_start stops there first)
BLOCKS = 0x200000000       # the zone's nine blocks, each at its own 64 KB-aligned address
POOL = 0x300000000         # scratch: the XZoneMemory table, the dvars (DVAR_AT), DB_GetXAssetName's argument
DVAR_AT = POOL + 0x800     # each DVARS entry gets 0x80 bytes here, in DVARS order
LINK_POOL = POOL + 0x100000  # LINK_ASSET's entries and header copies: per asset, 16-aligned, a 0x10-byte entry
                             # then the copy (the same addresses from both engines, so their memory compares)
POOL_SIZE = 0x10000000
HEAP = 0x400000000         # the emulated CRT heap (malloc)
HEAP_SIZE = 0x40000000


SIZE_HANDLERS = 0x1405527D0   # DB_GetXAssetTypeSize's table: one `mov eax, size; ret` per type
NAME_HANDLERS = 0x1405524F0   # DB_GetXAssetName's table
# Types with no handler in iw5mp_ship (null in both tables): the Store MP exe cannot load them.
UNSUPPORTED = {23: "ui_map", 30: "snddriverglobals", 34: "aitype", 35: "mptype", 36: "character",
               37: "xmodelalias"}


def asset_size(emu, typ):
    """DB_GetXAssetTypeSize, the game's own (1400F4770); None for a type the exe has no handler for."""
    S = getattr(emu, 'S', None) or for_build()
    if emu.q(S.SIZE_HANDLERS + 8 * typ) == 0:
        return None
    return emu.call(S.GET_ASSET_SIZE, typ) & 0xFFFFFFFF


def name_offsets(emu):
    """Where each type's header keeps its name pointer, read from DB_GetXAssetName's handlers: each is
    `mov rax, [rcx]; mov rax, [rax + off]; ret` (48 8B 01 48 8B 00 C3 for off 0, 48 8B 01 48 8B 40 off C3)."""
    S = getattr(emu, 'S', None) or for_build()
    out = []
    for t in range(46):
        h = emu.q(S.NAME_HANDLERS + 8 * t)
        if h == 0:
            out.append(None)
            continue
        code = bytes(emu.mu.mem_read(h, 8))
        if code[:6] == bytes.fromhex("488b01488b00") and code[6] == 0xC3:
            out.append(0)
        elif code[:6] == bytes.fromhex("488b01488b40") and code[7] == 0xC3:
            out.append(code[6])
        elif code[:6] == bytes.fromhex("488b01488910"):
            out.append(None)  # 46's slot: the setter of the table's next entry, not a type
        else:
            raise ValueError(f"type {t}: name handler {h:#x} is not a plain field read: {code.hex()}")
    return out


def asset_name(emu, typ, header):
    """DB_GetXAssetName, the game's own (1400F4750), on an XAsset built in scratch memory."""
    import struct
    S = getattr(emu, 'S', None) or for_build()
    if emu.q(S.NAME_HANDLERS + 8 * typ) == 0:
        return None
    scratch = POOL
    emu.mu.mem_write(scratch, struct.pack("<QQ", typ, header))
    return emu.cstr(emu.call(S.GET_ASSET_NAME, scratch))


# --- other builds ---
# Single player (iw5sp_ship) loads zones with the same code (tools/match/parallel.py pairs it function by function:
# tools/assets/loaders/pair_builds.py), so its stand-ins are these, at its own addresses.
BUILDS = ('iw5mp_ship', 'iw5sp_ship')
_ADDRESS_NAMES = ('READ', 'LINK_ASSET', 'SL_GET_STRING', 'INIT_STREAMS', 'PUSH_STREAM', 'POP_STREAM', 'LOAD_STREAM',
                  'ALLOC_STREAM_POS_8', 'LOAD_SCRIPT_STRING_LIST', 'LOAD_XASSET', 'CREATE_TEXTURE', 'FIND_ASSET',
                  'GET_ASSET_NAME', 'GET_ASSET_SIZE', 'G_ASSET_LIST', 'G_SCRIPT_STRING_LIST', 'G_VAR_XASSET',
                  'G_BLOCK_POS', 'G_STREAM_POS', 'G_STREAM_BLOCK', 'ASSET_LIST', 'SIZE_HANDLERS', 'NAME_HANDLERS')


def build_of(exe_bytes):
    """The target.toml build whose exe has these bytes (None for any other file)."""
    import hashlib
    import tomllib
    from pathlib import Path
    digest = hashlib.sha256(exe_bytes).hexdigest()
    cfg = tomllib.loads((Path(__file__).resolve().parents[3] / 'target.toml').read_text())
    return next((b['id'] for b in cfg['build'] if b.get('exe', {}).get('sha256') == digest), None)


def pair(build, va):
    """Multiplayer's address `va` in another build (analysis/<build>/match/parallel.tsv: the loaders and the
    functions the readers use, with what they read); multiplayer's own unchanged. An unpaired address is an error."""
    import csv
    from pathlib import Path
    if build == 'iw5mp_ship':
        return va
    with open(Path(__file__).resolve().parents[3] / 'analysis' / build / 'match' / 'parallel.tsv') as f:
        for r in csv.DictReader(f, delimiter='\t'):
            if int(r['a'], 16) == va:
                return int(r['b'], 16)
    raise KeyError(f'{va:X} has no pair in analysis/{build}/match/parallel.tsv')


def for_build(build='iw5mp_ship'):
    """This module's names for a build: multiplayer's as written above; another build's addresses through its
    pairing with multiplayer (analysis/<build>/match/parallel.tsv), its translated set from its own target.toml
    commit_signatures (the loader range first, then the functions outside it, which there are the same ones paired
    plus any the build adds). An address the pairing lacks is an error, never a guess."""
    import csv
    import tomllib
    from pathlib import Path
    from types import SimpleNamespace
    g = {k: v for k, v in globals().items() if k.isupper()}
    if build == 'iw5mp_ship':
        return SimpleNamespace(BUILD=build, **g)
    if build not in BUILDS:
        raise ValueError(f'{build}: no stand-ins (stand_ins.BUILDS)')
    root = Path(__file__).resolve().parents[3]
    pairs = {}
    with open(root / 'analysis' / build / 'match' / 'parallel.tsv') as f:
        for r in csv.DictReader(f, delimiter='\t'):
            pairs[int(r['a'], 16)] = int(r['b'], 16)

    def m(a):
        if a not in pairs:
            raise KeyError(f'{a:X} has no pair in analysis/{build}/match/parallel.tsv')
        return pairs[a]
    for k in _ADDRESS_NAMES:
        g[k] = m(g[k])
    g['SKIPPED'] = {m(a): why for a, why in SKIPPED.items()}
    g['DVARS'] = {m(a): v for a, v in DVARS.items()}
    cfg = next(b for b in tomllib.loads((root / 'target.toml').read_text())['build'] if b['id'] == build)
    ranges = [(int(r['start'], 16), int(r['end'], 16)) for r in cfg['commit_signatures']]
    g['TRANSLATED_RANGES'] = ranges[:1]
    g['TRANSLATED_OUTSIDE'] = {a for a, _ in ranges[1:]}
    missing = {m(a) for a in TRANSLATED_OUTSIDE} - g['TRANSLATED_OUTSIDE']
    if missing:
        raise ValueError(f'{build}: commit_signatures lacks {sorted(missing)}')
    return SimpleNamespace(BUILD=build, **g)
