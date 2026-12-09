#!/usr/bin/env python3
"""Load a Store zone with the Store exe's own loaders, decompiled and run as Python (docs/assets/loader-translation.md).

    python3 tools/assets/loaders/load.py <iw5mp_ship.exe> <zone.ff> [...]

Everything that reads the zone is iw5mp_ship's code as Ghidra decompiled it (analysis/iw5mp_ship/pseudocode), run
with the decompiler's types by compiler.py; only the stand-ins in stand_ins.py are Python, the same ones
tests/assets/zone_emu.py uses around the real machine code. Memory starts zeroed: the blocks are allocated at
stand_ins.BLOCKS, the exe's globals at their own addresses. The exe image backs memory, as mapped at its base, for
the tables the loaders read (the asset size and name handlers).
"""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import stand_ins as S  # noqa: E402
from c_model import Mem  # noqa: E402
from compiler import Machine  # noqa: E402
from source import pseudocode, recorded_types  # noqa: E402
import fastfile  # noqa: E402  (tools/assets/fastfile.py)
from zone import ASSET_TYPES  # noqa: E402

_SOURCE = None


class Untranslated(RuntimeError):
    pass


class WatchedMem(Mem):
    """Memory that remembers where each 8-byte value was last stored. The loaders store a pointer field's new value
    (the stream position) just before they load what it points at, so the store tells which field an allocation
    belongs to (ZoneLoad.field_sizes)."""

    def __init__(self, backing=None):
        super().__init__(backing)
        self.last_store = {}

    def write(self, a, b):
        # only stores into zone data (the blocks, the header pool and the heap), not into the exe's globals or the
        # C stack
        if len(b) == 8 and S.BLOCKS <= a < S.HEAP + S.HEAP_SIZE:
            self.last_store[int.from_bytes(b, 'little')] = a
        super().write(a, b)


def image(path):
    """The exe mapped at its base, for Mem's backing: page address -> bytes."""
    import pefile
    pe = pefile.PE(path, fast_load=True)
    base = pe.OPTIONAL_HEADER.ImageBase
    img = bytearray(pe.OPTIONAL_HEADER.SizeOfImage)
    raw = pe.__data__
    img[:pe.OPTIONAL_HEADER.SizeOfHeaders] = raw[:pe.OPTIONAL_HEADER.SizeOfHeaders]
    for sec in pe.sections:
        n = min(sec.SizeOfRawData, sec.Misc_VirtualSize)
        img[sec.VirtualAddress:sec.VirtualAddress + n] = raw[sec.PointerToRawData:sec.PointerToRawData + n]
    img = bytes(img)

    def backing(page, size):
        o = page - base
        if 0 <= o < len(img):
            return img[o:o + size].ljust(size, b'\0')
        return None
    return backing


class ZoneLoad:
    def __init__(self, data, backing=None):
        global _SOURCE
        if _SOURCE is None:
            _SOURCE = (pseudocode(), recorded_types())
        src, rec = _SOURCE
        self.mem = WatchedMem(backing)
        self.field_sizes = {}       # pointer field address -> bytes the loaders loaded for it
        self.allocations = {}       # address -> (size, block) of every allocating Load_Stream
        self.data = data
        self.pos = fastfile.XFILE_SIZE
        self.block_sizes = fastfile.parse_xfile(data)['blockSize']
        self.assets = []            # (type, header) of each asset-list entry, after loading
        self.linked = []            # (type, header copy) as each loader linked it
        self.pool = S.POOL + 0x100000
        self.heap = S.HEAP
        self.script_strings = []
        self.missing = []           # (type, name) asked for by name and not linked by this load
        self.by_name = {}
        hooks = {S.READ: self._read, S.LINK_ASSET: self._link, S.FIND_ASSET: self._find,
                 S.SL_GET_STRING: self._sl, S.LOAD_STREAM: self._load_stream,
                 'malloc': self._malloc, 'free': lambda M, a: 0, 'strstr': self._strstr,
                 'strlen': lambda M, a: len(self._cstr(a[0])),
                 'tolower': lambda M, a: (a[0] | 0x20) if 65 <= (a[0] & 0xFF) <= 90 else a[0]}
        for a in S.SKIPPED:
            hooks[a] = lambda M, args: 0

        def translated(va):
            return va in S.TRANSLATED_OUTSIDE or any(a <= va < b for a, b in S.TRANSLATED_RANGES)
        self.M = Machine(self.mem, lambda va: src.get(va) if translated(va) else None, hooks, rec)
        func = self.M.func

        def checked(va):
            if not translated(va):
                raise Untranslated(f'{va:X} is outside the translated loaders and has no stand-in (stand_ins.py)')
            return func(va)
        self.M.func = checked
        self.name_at = [self._name_offset(t) for t in range(len(ASSET_TYPES))]

    # --- helpers ---
    def _w(self, a, fmt, *v):
        self.mem.write(a, struct.pack(fmt, *v))

    def _r(self, a, fmt):
        return struct.unpack(fmt, self.mem.read(a, struct.calcsize(fmt)))

    def _cstr(self, a):
        out = bytearray()
        while a and len(out) < 4096:
            b = self.mem.read(a, 64)
            i = b.find(b'\0')
            out += b if i < 0 else b[:i]
            if i >= 0:
                break
            a += 64
        return bytes(out)

    def header_size(self, t):
        h = self._r(S.SIZE_HANDLERS + 8 * t, '<Q')[0]
        if not h:
            return None
        code = self.mem.read(h, 6)
        if code[0] != 0xB8 or code[5] != 0xC3:
            raise RuntimeError(f'size handler of type {t} is not mov eax, imm32; ret: {code.hex()}')
        return int.from_bytes(code[1:5], 'little')

    def _name_offset(self, t):
        h = self._r(S.NAME_HANDLERS + 8 * t, '<Q')[0]
        if not h:
            return None
        code = self.mem.read(h, 8)
        if code[:6] == bytes.fromhex('488b01488b00'):
            return 0
        if code[:6] == bytes.fromhex('488b01488b40'):
            return code[6]
        return None

    def pool_alloc(self, n):
        a = self.pool
        self.pool += (n + 15) & ~15
        return a

    # --- stand-ins (the same as tests/assets/zone_emu.py's) ---
    def _read(self, M, args):
        dst, size = args[0], args[1] & 0xFFFFFFFF
        if self.pos + size > len(self.data):
            raise EOFError(f'zone ends at {len(self.data):#x}; read of {size:#x} at {self.pos:#x}')
        if dst:
            self.mem.write(dst, self.data[self.pos:self.pos + size])
        self.pos += size
        return 0

    def _load_stream(self, M, args):
        start, ptr, size = args[0] & 0xFF, args[1], args[2] & 0xFFFFFFFF
        if start and size < 0x80000000:
            # an empty array's pointer is only where the stream was: the store is used up either way
            field = self.mem.last_store.pop(ptr, None)
            if field is not None:
                self.field_sizes[field] = size
            if size:
                self.allocations[ptr] = (size, self._r(S.G_STREAM_BLOCK, '<I')[0])
        return M.func(S.LOAD_STREAM).run(args)

    def _link(self, M, args):
        t, header = args[0] & 0xFFFFFFFF, self._r(args[1], '<Q')[0]
        size = self.header_size(t)
        copy = self.pool_alloc(size)
        self.mem.write(copy, self.mem.read(header, size))
        for f in [f for f in self.field_sizes if header <= f < header + size]:
            self.field_sizes[copy + f - header] = self.field_sizes.pop(f)
        e = self.pool_alloc(0x18)
        self._w(e, '<Q', t)
        self._w(e + 8, '<Q', copy)
        self.linked.append((t, copy))
        if self.name_at[t] is not None:
            name = self._cstr(self._r(copy + self.name_at[t], '<Q')[0]).lstrip(b',').lower()
            self.by_name[(t, name)] = copy
        return e

    def _find(self, M, args):
        t, name = args[0] & 0xFFFFFFFF, self._cstr(args[1])
        header = self.by_name.get((t, name.lower()), 0)
        if not header:
            self.missing.append((t, name))
        return header

    def _sl(self, M, args):
        self.script_strings.append(self._cstr(args[0]))
        return len(self.script_strings)

    def _malloc(self, M, args):
        a = self.heap = (self.heap + 15) & ~15
        self.heap += args[0]
        return a

    def _strstr(self, M, args):
        hay, needle = self._cstr(args[0]), self._cstr(args[1])
        i = hay.find(needle)
        return 0 if i < 0 else args[0] + i

    # --- DB_LoadXFile's tail (1400F4F30), after the XFile is read ---
    def run(self):
        table = S.POOL
        addr, self.blocks = S.BLOCKS, []
        for i, size in enumerate(self.block_sizes):
            self.blocks.append(addr)
            self._w(table + 16 * i, '<QQ', addr, size)
            addr += (size + 0x10000 + 0xFFFF) & ~0xFFFF
        M = self.M
        M.call(S.INIT_STREAMS, [table])
        lst = S.ASSET_LIST
        self._w(S.G_ASSET_LIST, '<Q', lst)
        self._read(M, [lst, S.XASSETLIST_SIZE])
        M.call(S.PUSH_STREAM, [3])
        self._w(S.G_SCRIPT_STRING_LIST, '<Q', lst)
        M.call(S.LOAD_SCRIPT_STRING_LIST, [0])
        M.call(S.POP_STREAM, [])
        M.call(S.PUSH_STREAM, [3])
        if self._r(lst + 0x18, '<Q')[0]:
            p = M.call(S.ALLOC_STREAM_POS_8, [])
            self._w(lst + 0x18, '<Q', p)
            count = self._r(lst + 0x10, '<I')[0]
            M.call(S.LOAD_STREAM, [1, p, count << 4])
            for k in range(count):
                self._w(S.G_VAR_XASSET, '<Q', p + 16 * k)
                M.call(S.LOAD_XASSET, [0])
                self.assets.append(self._r(p + 16 * k, '<I4xQ'))
        M.call(S.POP_STREAM, [])
        return self


def main():
    backing = image(sys.argv[1])
    for path in sys.argv[2:]:
        _, data = fastfile.read_zone(Path(path).read_bytes())
        z = ZoneLoad(data, backing).run()
        names = {}
        for t, _ in z.assets:
            names[ASSET_TYPES[t]] = names.get(ASSET_TYPES[t], 0) + 1
        print(f'{path}: {len(z.assets)} assets {names}; {len(z.linked)} linked; read {z.pos:#x} of {len(data):#x}')


if __name__ == '__main__':
    main()
