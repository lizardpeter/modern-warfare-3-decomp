#!/usr/bin/env python3
"""Load a zone with the Store exe's own loader code, run in Unicorn: the ground truth the translated loaders and the
readers are checked against (docs/assets/loader-translation.md).

    python3 tests/assets/zone_emu.py <iw5mp_ship.exe> <zone.ff> [--limit N] [--all]

What runs as the game's code: the tail of DB_LoadXFile (1400F4F30) from the XAssetList on, so Load_ScriptStringList
(1400FCA10), Load_XAsset (140102120) and every Load_<T>Ptr / Load_<T> it reaches, the stream primitives (Load_Stream
140111350, push/pop 1401111F0/1401111B0, block switch 140111240, DB_AllocStreamPos 140111070, alias resolution
1401112F0/140111320, insert-pointer slots 140111130) and the XString loaders. What is Python (stand_ins.py):

- the file read DB_LoadXFileData 1400F54F0 (copies the next bytes of the inflated zone);
- DB_LinkXAssetEntry 14010CF50 (copies the header into a pool and returns an entry whose +8 is the copy);
- SL_GetStringOfSize 140295990 (returns 1-based indices in the order strings are added);
- whatever else stand_ins.SKIPPED lists, each with the reason.

Blocks are allocated from the XFile's nine sizes and handed to the game's own DB_InitStreams (1401110A0). A call into
an import stops the run with the import's name and the call chain.
"""
import argparse
import struct
import sys
from pathlib import Path

import pefile
from unicorn import UC_ARCH_X86, UC_HOOK_BLOCK, UC_HOOK_CODE, UC_HOOK_MEM_WRITE, UC_HOOK_MEM_UNMAPPED, UC_MODE_64, Uc, UcError
from unicorn.x86_const import (UC_X86_REG_GS_BASE, UC_X86_REG_R8, UC_X86_REG_R9, UC_X86_REG_RAX, UC_X86_REG_RCX,
                               UC_X86_REG_RDX, UC_X86_REG_RIP, UC_X86_REG_RSP)

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "assets"))
sys.path.insert(0, str(ROOT / "tools" / "assets" / "loaders"))
import fastfile  # noqa: E402
import zone  # noqa: E402
import stand_ins  # noqa: E402
from stand_ins import *  # noqa: E402,F401,F403  the emulator's memory layout, shared with the translated loaders


def _cbytes(emu, a):
    out = bytearray()
    while (c := emu.mu.mem_read(a + len(out), 1)[0]) != 0:
        out.append(c)
    return bytes(out)


def _memset(emu, a, c, n):
    emu.mu.mem_write(a, bytes([c & 0xFF]) * n)
    return a


def _memcpy(emu, a, b, n):
    emu.mu.mem_write(a, bytes(emu.mu.mem_read(b, n)))
    return a


def _strstr(emu, h, n, *_):
    hay, needle = _cbytes(emu, h), _cbytes(emu, n)
    i = hay.find(needle)
    return 0 if i < 0 else h + i


def _malloc(emu, n, *_):
    """The CRT heap: a bump allocator in its own region (the sound system copies loaded sound data into a
    malloc'd buffer, 1403597E0 -> 14030D4E0)."""
    a = emu.heap = (emu.heap + 15) & ~15
    if a + n > HEAP + HEAP_SIZE:
        raise MemoryError("emulated CRT heap full")
    emu.heap += n
    return a


# The C runtime functions the loaders were measured to call, with their standard meaning.
CRT = {"memset": _memset, "memcpy": _memcpy, "memmove": _memcpy, "strstr": _strstr, "malloc": _malloc, "free": lambda emu, *_: 0,
       "strlen": lambda emu, a, *_: len(_cbytes(emu, a)),
       "tolower": lambda emu, c, *_: ord(chr(c & 0xFF).lower()) if 65 <= (c & 0xFF) <= 90 else c & 0xFFFFFFFF}


class ZoneEmu:
    def __init__(self, exe_path, data: bytes):
        raw = Path(exe_path).read_bytes()
        build = stand_ins.build_of(raw)
        if build not in stand_ins.BUILDS:
            raise SystemExit(f"{exe_path}: not a Store exe stand_ins.py knows (target.toml: {stand_ins.BUILDS})")
        self.S = stand_ins.for_build(build)
        pe = pefile.PE(data=raw, fast_load=True)
        mu = self.mu = Uc(UC_ARCH_X86, UC_MODE_64)
        mu.mem_map(IMAGE, (pe.OPTIONAL_HEADER.SizeOfImage + 0xFFF) & ~0xFFF)
        for s in pe.sections:
            d = s.get_data()
            if d:
                mu.mem_write(IMAGE + s.VirtualAddress, d[:s.Misc_VirtualSize] if s.Misc_VirtualSize else d)
        pe.parse_data_directories(directories=[pefile.DIRECTORY_ENTRY["IMAGE_DIRECTORY_ENTRY_IMPORT"]])
        mu.mem_map(STUB, 0x10000)
        mu.mem_write(STUB, b"\xC3" * 0x10000)
        self.imports = {}
        for imp in pe.DIRECTORY_ENTRY_IMPORT:
            for f in imp.imports:
                a = STUB + len(self.imports) * 16
                self.imports[a] = (imp.dll.decode() + "!" + (f.name.decode() if f.name else f"#{f.ordinal}"))
                mu.mem_write(f.address, struct.pack("<Q", a))
        mu.mem_map(STACK - 0x200000, 0x400000)
        mu.mem_map(TEB, 0x10000)
        mu.mem_map(TLS, 0x10000)
        mu.mem_write(TEB + 0x30, struct.pack("<Q", TEB))
        mu.mem_write(TEB + 0x58, struct.pack("<Q", TLS))            # ThreadLocalStoragePointer
        mu.mem_write(TLS, struct.pack("<Q", TLS + 0x1000) * 64)     # every TLS index -> one zeroed block
        mu.reg_write(UC_X86_REG_GS_BASE, TEB)
        mu.mem_map(POOL, POOL_SIZE)
        self.pool = POOL + 0x1000
        mu.mem_map(HEAP, HEAP_SIZE)
        self.heap = HEAP

        self.data, self.pos = data, fastfile.XFILE_SIZE
        self.strings = []
        self.field_sizes = None
        self.list_assets = []  # the asset list's entries after loading: (type, header)
        self.assets = []       # (type, header address in the pool, stream position after the asset)
        self.limit = 0

        # blocks: sizes from the XFile, each mapped at its own address; XZoneMemory: {data, size} x 9, then the
        # vertex/index buffer copy targets at +0x90/+0x98 (140111240), left null
        sizes = fastfile.parse_xfile(data)["blockSize"]
        self.blocks, addr = [], BLOCKS
        for size in sizes:
            self.blocks.append((addr, size))
            if size:
                mu.mem_map(addr, (size + 0xFFFF) & ~0xFFFF)
            addr += (size + 0x10000 + 0xFFFF) & ~0xFFFF
        # the temp block (0) is rewound by every pop (1401111B0), so its use is its high-water mark
        self.temp_high = 0
        if sizes[0]:
            def temp_write(mu, access, a, size, value, ud):
                self.temp_high = max(self.temp_high, a + size - BLOCKS)
            mu.hook_add(UC_HOOK_MEM_WRITE, temp_write, begin=BLOCKS, end=BLOCKS + sizes[0] - 1)
        self.zone_memory = self.pool
        self.pool += 0x100
        mu.mem_write(self.zone_memory, b"".join(struct.pack("<QQ", a, s) for a, s in self.blocks) + b"\0" * 0x10)

        for i, (at, (_, value)) in enumerate(self.S.DVARS.items()):   # a dvar_t with only its current value set
            dvar = DVAR_AT + 0x80 * i
            mu.mem_write(dvar + 0x10, struct.pack("<Q", int(value)))
            self.wq(at, dvar)
        self.pool = LINK_POOL

        self.name_at = name_offsets(self)
        self.by_name = {}      # (type, lower-case name) -> header copy, as linked
        self.missing = []      # (type, name) the zone asked for by name but did not hold
        hooks = {self.S.READ: self._read, self.S.LINK_ASSET: self._link, self.S.SL_GET_STRING: self._sl_get_string,
                 self.S.FIND_ASSET: self._find}
        hooks.update({a: self._skip for a in self.S.SKIPPED})
        self.hooks = hooks
        for a in hooks:
            mu.hook_add(UC_HOOK_CODE, self._dispatch, begin=a, end=a)
        mu.hook_add(UC_HOOK_CODE, self._on_import, begin=STUB, end=STUB + 0xFFFF)
        mu.hook_add(UC_HOOK_MEM_UNMAPPED, self._unmapped)
        # header sizes from the game's own DB_GetXAssetTypeSize, asked up front: a hook must not run the emulator
        self.sizes = [asset_size(self, t) for t in range(len(zone.ASSET_TYPES))]
        self.call(self.S.INIT_STREAMS, self.zone_memory)

    # --- calling convention helpers ---
    def call(self, fn, *args):
        mu = self.mu
        sp = STACK - 0x10000
        mu.mem_write(sp, struct.pack("<Q", RET) + b"\0" * 0x20 + b"".join(struct.pack("<Q", a) for a in args[4:]))
        mu.reg_write(UC_X86_REG_RSP, sp)
        for reg, v in zip((UC_X86_REG_RCX, UC_X86_REG_RDX, UC_X86_REG_R8, UC_X86_REG_R9), args):
            mu.reg_write(reg, v)
        mu.emu_start(fn, RET)
        return mu.reg_read(UC_X86_REG_RAX)

    def _ret(self, mu, value=None):
        sp = mu.reg_read(UC_X86_REG_RSP)
        mu.reg_write(UC_X86_REG_RIP, struct.unpack("<Q", mu.mem_read(sp, 8))[0])
        mu.reg_write(UC_X86_REG_RSP, sp + 8)
        if value is not None:
            mu.reg_write(UC_X86_REG_RAX, value)

    def _dispatch(self, mu, addr, size, ud):
        self.hooks[addr](mu)

    def q(self, a):
        return struct.unpack("<Q", self.mu.mem_read(a, 8))[0]

    def d(self, a):
        return struct.unpack("<I", self.mu.mem_read(a, 4))[0]

    def wq(self, a, v):
        self.mu.mem_write(a, struct.pack("<Q", v))

    # --- Python stand-ins ---
    def _read(self, mu):
        dst, n = mu.reg_read(UC_X86_REG_RCX), mu.reg_read(UC_X86_REG_RDX) & 0xFFFFFFFF
        if self.pos + n > len(self.data):
            raise EOFError(f"read of {n:#x} at {self.pos:#x} passes the end of the zone ({len(self.data):#x})")
        if dst:
            mu.mem_write(dst, self.data[self.pos:self.pos + n])
            if BLOCKS <= dst < BLOCKS + self.blocks[0][1]:    # Python writes do not reach the write hook
                self.temp_high = max(self.temp_high, dst + n - BLOCKS)
        self.pos += n
        self._ret(mu)

    def _link(self, mu):
        typ, pheader = mu.reg_read(UC_X86_REG_RCX) & 0xFFFFFFFF, mu.reg_read(UC_X86_REG_RDX)
        header = self.q(pheader)
        size = self.sizes[typ]
        self.pool = (self.pool + 15) & ~15
        entry, copy = self.pool, self.pool + 0x10
        if copy + size > POOL + POOL_SIZE:
            raise MemoryError("asset pool full")
        mu.mem_write(copy, bytes(mu.mem_read(header, size)))
        mu.mem_write(entry, struct.pack("<QQ", typ, copy))
        if self.field_sizes is not None:      # the header's fields move with it (the temp block is reused)
            for f in [f for f in self.field_sizes if header <= f < header + size]:
                self.field_sizes[copy + f - header] = self.field_sizes.pop(f)
        self.pool = copy + size
        self.assets.append((typ, copy, self.pos))
        if self.name_at[typ] is not None:
            name = self.cstr(self.q(copy + self.name_at[typ]))
            if name is not None:
                self.by_name[(typ, name.lstrip(",").lower())] = copy
        if self.limit and len(self.assets) >= self.limit:
            mu.emu_stop()
        self._ret(mu, entry)

    def _find(self, mu):
        typ, p = mu.reg_read(UC_X86_REG_RCX) & 0xFFFFFFFF, mu.reg_read(UC_X86_REG_RDX)
        name = self.cstr(p) or ""
        header = self.by_name.get((typ, name.lower()), 0)
        if not header:
            self.missing.append((typ, name))
        self._ret(mu, header)

    def _sl_get_string(self, mu):
        p = mu.reg_read(UC_X86_REG_RCX)
        s = bytearray()
        while (c := mu.mem_read(p + len(s), 1)[0]) != 0:
            s.append(c)
        self.strings.append(s.decode("latin-1"))
        self._ret(mu, len(self.strings))

    def _skip(self, mu):
        self._ret(mu, 0)

    def _on_import(self, mu, addr, size, ud):
        name = self.imports.get(addr, hex(addr))
        fn = name.split("!")[1]
        if fn in CRT:
            self._ret(mu, CRT[fn](self, *(mu.reg_read(r) for r in (UC_X86_REG_RCX, UC_X86_REG_RDX, UC_X86_REG_R8))))
            return
        raise RuntimeError(f"import {name} called; {self.where()}")

    def where(self):
        """Return addresses on the stack (the call chain, innermost first), the stream position, the last asset."""
        sp = self.mu.reg_read(UC_X86_REG_RSP)
        stack = bytes(self.mu.mem_read(sp, max(8, min(0x40000, STACK - 0x10000 - sp + 8))))
        chain = [v for (v,) in struct.iter_unpack("<Q", stack[:len(stack) & ~7]) if 0x140001000 <= v < 0x140460000]
        last = zone.ASSET_TYPES[self.assets[-1][0]] if self.assets else None
        return (f"stream at {self.pos:#x}, {len(self.assets)} assets linked (last {last}); "
                f"chain {' '.join(f'{v:X}' for v in chain[:24])}")

    def _unmapped(self, mu, access, address, size, value, ud):
        rip = mu.reg_read(UC_X86_REG_RIP)
        print(f"unmapped access {address:#x} (size {size}) at {rip:#x}, stream at {self.pos:#x}", file=sys.stderr)
        return False

    def cstr(self, a, limit=256):
        try:
            b = bytes(self.mu.mem_read(a, limit))
        except UcError:
            return None
        return b.split(b"\0")[0].decode("latin-1") if b"\0" in b else None

    def name(self, typ, header):
        return asset_name(self, typ, header)

    # --- the zone: DB_LoadXFile 1400F4F30 after DB_InitStreams ---
    def load(self, limit=0):
        self.limit = limit
        try:
            lst = self.S.ASSET_LIST
            self.wq(self.S.G_ASSET_LIST, lst)
            self.mu.mem_write(lst, self.data[self.pos:self.pos + 0x20])
            self.pos += 0x20
            self.call(self.S.PUSH_STREAM, 3)
            self.wq(self.S.G_SCRIPT_STRING_LIST, lst)
            self.call(self.S.LOAD_SCRIPT_STRING_LIST, 0)
            self.call(self.S.POP_STREAM)
            self.call(self.S.PUSH_STREAM, 3)
            if self.q(lst + 0x18):
                p = self.call(self.S.ALLOC_STREAM_POS_8)
                self.wq(lst + 0x18, p)
                count = self.d(lst + 0x10)
                self.call(self.S.LOAD_STREAM, 1, p, count << 4)
                for i in range(count):
                    self.wq(self.S.G_VAR_XASSET, p + 16 * i)
                    self.call(self.S.LOAD_XASSET, 0)
                    self.list_assets.append((self.d(p + 16 * i), self.q(p + 16 * i + 8)))
                    if self.limit and len(self.assets) >= self.limit:
                        break
            self.call(self.S.POP_STREAM)
        except UcError as e:
            raise RuntimeError(f"{e} at {self.mu.reg_read(UC_X86_REG_RIP):X}; {self.where()}") from None
        self.list_header = bytes(self.mu.mem_read(self.S.ASSET_LIST, 0x20))

    def track_fields(self):
        """Record what the loaders allocate and which field each allocation belongs to, as the translated loaders do
        (tools/assets/loaders/load.py): every Load_Stream with atStreamStart set and a size is an allocation
        (self.allocations: address -> (size, block)); the 8-byte store of that address made just before it tells
        the field (self.field_sizes: field address -> size). tools/assets/view.py reads these."""
        self.allocations, self.field_sizes, self.last_store = {}, {}, {}

        def store(mu, access, a, size, value, ud):
            if size == 8:
                self.last_store[value & 0xFFFFFFFFFFFFFFFF] = a

        def load_stream(mu, a, size, ud):
            start, ptr, n = (mu.reg_read(UC_X86_REG_RCX) & 0xFF, mu.reg_read(UC_X86_REG_RDX),
                             mu.reg_read(UC_X86_REG_R8) & 0xFFFFFFFF)
            if start and n < 0x80000000:
                # an empty array's pointer is only where the stream was: the next allocation there is not its
                # (so the store is used up either way)
                field = self.last_store.pop(ptr, None)
                if field is not None:
                    self.field_sizes[field] = n
                if n:
                    self.allocations[ptr] = (n, self.d(self.S.G_STREAM_BLOCK))
        self.mu.hook_add(UC_HOOK_MEM_WRITE, store, begin=BLOCKS, end=HEAP + HEAP_SIZE)
        self.mu.hook_add(UC_HOOK_CODE, load_stream, begin=self.S.LOAD_STREAM, end=self.S.LOAD_STREAM)

    def record_coverage(self):
        """Record the address of every basic block the game's code runs (self.covered)."""
        self.covered = set()
        self.mu.hook_add(UC_HOOK_BLOCK, lambda mu, a, size, ud: self.covered.add(a), begin=IMAGE, end=IMAGE + 0x460000)

    # --- the interface tools/assets/view.py reads (the same as tools/assets/loaders/load.py's ZoneLoad) ---
    class _Mem:
        def __init__(self, mu):
            self.mu = mu

        def read(self, a, n):
            return bytes(self.mu.mem_read(a, n))

    @property
    def mem(self):
        return self._Mem(self.mu)

    @property
    def linked(self):
        return [(t, h) for t, h, _ in self.assets]

    missing_headers = ()

    def _cstr(self, a):
        return (self.cstr(a, 4096) or "").encode("latin-1")

    def blocks_used(self):
        """Bytes of each block the loaders used: each block's stream position minus its base (the current block's
        position is the stream position itself, 1401110A0/140111240); for the temp block, the highest byte written."""
        cur = self.d(self.S.G_STREAM_BLOCK)
        out = []
        for i, (base, _) in enumerate(self.blocks):
            p = self.q(self.S.G_STREAM_POS) if i == cur else self.q(self.S.G_BLOCK_POS + 8 * i)
            out.append(self.temp_high if i == 0 else p - base)
        return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exe")
    ap.add_argument("zone")
    ap.add_argument("--limit", type=int, default=0)
    ap.add_argument("--all", action="store_true", help="list every asset linked (index, type, name, header, end)")
    ap.add_argument("--coverage", help="write the basic blocks the game's code ran to this file (hex, one a line)")
    a = ap.parse_args()
    _, data = fastfile.read_zone(Path(a.zone).read_bytes())
    emu = ZoneEmu(a.exe, data)
    if a.coverage:
        emu.record_coverage()
    emu.load(a.limit)
    if a.coverage:
        Path(a.coverage).write_text("".join(f"{x:X}\n" for x in sorted(emu.covered)))
    print(f"{len(emu.strings)} script strings, {len(emu.assets)} assets linked, {len(emu.missing)} references by "
          f"name to other zones, stream at {emu.pos:#x} of {len(data):#x}")
    sizes = [size for _, size in emu.blocks]
    used = emu.blocks_used()
    # the temp block's size counts the XAssetList's 0x20 bytes, which DB_LoadXFile reads into a global (141206D70)
    # instead: measured on every zone (docs/assets/zones.md)
    expect = [max(0, sizes[0] - XASSETLIST_SIZE)] + sizes[1:]
    print(f"blocks: size {sizes}\n        used {used}" + ("" if used == expect else "  MISMATCH"))
    for i, (t, h, end) in enumerate(emu.assets):
        if a.all or i < 40:
            print(f"{i:5d}\t{zone.ASSET_TYPES[t]}\t{emu.name(t, h)}\t{h:#x}\t{end:#x}")


if __name__ == "__main__":
    main()
