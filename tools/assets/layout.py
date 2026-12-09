"""Struct layouts for the Store's x64 zone data: the Xbox 360 reference PDB's types
(analysis/iw5mp_xenon/pdb/types.h) at the x64 offsets predicted for them (pdb/layout_x64/, tools/pdb/layout64.py),
with the Store's own corrections (STORE_*).

    from layout import Layouts
    L = Layouts()
    L.struct('XModel')   # -> Struct(name, size, fields=[Field(name, offset, type)])

A type is one of:
    ('int', size, signed) | ('float', size) | ('bool',) | ('enum', name, size)
    ('ptr', type) | ('array', type, count) | ('struct', name) | ('void',)

The prediction lays out the Xbox 360 build's types with 8-byte pointers. It is checked, not assumed: the Store's
own size table (DB_GetXAssetTypeSize, 1405527D0) and the size of everything the loaders load for each pointer field
(the views' mismatch report, tests/assets/test_views.py: no mismatch on any of the 43 MP zones). The Xbox 360 and PC builds differ in the platform types
(materials and techniques, images, sounds, the world's renderer data): those are corrected here from the Store
loaders that read them (docs/assets/layouts.md).
"""
import re
from dataclasses import dataclass
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PDB = ROOT / 'analysis' / 'iw5mp_xenon' / 'pdb'
STORE_TYPES = Path(__file__).resolve().parent / 'store_types.h'

# Header and element sizes where the Store differs from the prediction, each from the Store loader that loads it.
STORE_SIZES = {
    # Load_clipMap_t 140103650 loads 0x200 bytes and follows every pointer at its predicted offset, the last pair
    # (dynEntCollList) at +0x1C0/+0x1C8; the 0x20 bytes after checksum (+0x1D0) are the Store's and not read by it
    'clipMap_t': 0x200,
}
NO_FIELDS = set()
# struct: (size, {field: offset}); fields not listed keep their predicted offsets.
STORE_OFFSETS = {}
# element structs the Store lays out larger with the same fields: struct: (size, why)
STORE_ELEMENT_SIZES = {}

SCALARS = {
    'int8_t': ('int', 1, True), 'char': ('int', 1, True), 'signed char': ('int', 1, True),
    'uint8_t': ('int', 1, False), 'unsigned char': ('int', 1, False),
    'int16_t': ('int', 2, True), 'short': ('int', 2, True), 'uint16_t': ('int', 2, False),
    'unsigned short': ('int', 2, False), 'wchar_t': ('int', 2, False),
    'int32_t': ('int', 4, True), 'int': ('int', 4, True), 'long': ('int', 4, True),
    'uint32_t': ('int', 4, False), 'unsigned int': ('int', 4, False), 'unsigned long': ('int', 4, False),
    'int64_t': ('int', 8, True), 'uint64_t': ('int', 8, False), '__int64': ('int', 8, True),
    'float': ('float', 4), 'double': ('float', 8), 'bool': ('bool',), 'void': ('void',),
}

HEAD = re.compile(r'^(struct|union|class) ([^\s{;]+) \{ /\* Size=0x([0-9a-f]+) \*/')
ENUM = re.compile(r'^enum ([^\s:{]+)\s*:\s*([\w ]+?)\s*\{')
MEMBER = re.compile(r'^\s*/\* 0x([0-9a-f]+) \*/ (.+?);(?: /\* BitPos=(\d+) \*/)?$')


@dataclass
class Field:
    name: str
    offset: int        # x64
    type: tuple
    bits: tuple = None  # (position, width) of a bit field


@dataclass
class Struct:
    name: str
    kind: str
    size: int          # x64
    fields: list


class Layouts:
    def __init__(self):
        self.raw, self.enums = {}, {}
        self._parse(PDB / 'types.h')
        self.x64 = {}
        for line in (PDB / 'layout_x64' / 'fields.tsv').read_text().splitlines()[1:]:
            t, f, _, o = line.split('\t')
            self.x64.setdefault(t, {}).setdefault(f, int(o, 16))
        self.sizes, self.aligns = {}, {}
        for line in (PDB / 'layout_x64' / 'types.tsv').read_text().splitlines()[1:]:
            f = line.split('\t')
            if f[7] != 'ok':        # the prediction could not lay it out (x86 mismatch, unknown member type)
                continue
            self.sizes.setdefault(f[0], int(f[3], 16))
            self.aligns.setdefault(f[0], int(f[4]))
        self.sizes.update(STORE_SIZES)
        self.sizes.update({k: v[0] for k, v in STORE_OFFSETS.items()})
        for k, (_, offsets) in STORE_OFFSETS.items():
            self.x64.setdefault(k, {}).update(offsets)
        self.sizes.update({k: v[0] for k, v in STORE_ELEMENT_SIZES.items()})
        # the Store's own layouts (store_types.h): offsets there are already x64
        store = {}
        self._parse(STORE_TYPES, store)
        for name, (kind, size, members) in store.items():
            self.raw[name] = (kind, size, members)
            self.x64[name] = {}
            for off, text, _ in members:
                self.x64[name].setdefault(self.decl(text)[0], off)
            self.sizes[name] = size
        self.store_types = set(store)
        self._cache = {}

    def _parse(self, path, into=None):
        into = self.raw if into is None else into
        cur = None
        for line in path.read_text(errors='replace').splitlines():
            m = HEAD.match(line)
            if m:
                cur = into.setdefault(m.group(2), (m.group(1), int(m.group(3), 16), []))
                if cur[2]:          # a second definition of the same name (pdb/type-variants.txt): keep the first
                    cur = None
                continue
            m = ENUM.match(line)
            if m:
                self.enums[m.group(1)] = SCALARS.get(m.group(2).strip(), ('int', 4, True))[1]
                cur = None
                continue
            if line.startswith('};'):
                cur = None
                continue
            if cur is None:
                continue
            m = MEMBER.match(line)
            if m:
                cur[2].append((int(m.group(1), 16), m.group(2), m.group(3)))

    # --- declarations ---
    def decl(self, text):
        """'const char* name[4]' -> (name, type, bitwidth)."""
        bits = None
        m = re.match(r'(.*?)\s*:\s*(\d+)$', text)
        if m:
            text, bits = m.group(1), int(m.group(2))
        dims = [int(d) for d in re.findall(r'\[(\d+)\]', text)]
        text = re.sub(r'\[\d+\]', '', text).strip()
        m = re.match(r'(.*?)([\w]+)$', text)
        base, name = m.group(1).strip(), m.group(2)
        stars = base.count('*')
        base = re.sub(r'\b(const|volatile|struct|union|enum|class)\b', '', base.replace('*', '')).strip()
        base = re.sub(r'\s+', ' ', base)
        t = self.base_type(base)
        for _ in range(stars):
            t = ('ptr', t)
        for d in reversed(dims):
            t = ('array', t, d)
        return name, t, bits

    def base_type(self, name):
        if name in SCALARS:
            return SCALARS[name]
        if name in self.enums:
            return ('enum', name, self.enums[name])
        return ('struct', name)

    # --- layouts ---
    def struct(self, name):
        s = self._cache.get(name)
        if s is None:
            kind, _, members = self.raw[name]
            offs = self.x64.get(name, {})
            fields = []
            nexts = [m[0] for m in members[1:]] + [None]
            for (x86, text, bitpos), nxt in zip(members, nexts):
                fname, t, bits = self.decl(text)
                if fname not in offs:
                    continue
                if name not in self.store_types and nxt is not None and nxt > x86:
                    t = self.pointee_dims(t, nxt - x86)
                if any(f.name == fname for f in fields):
                    continue
                fields.append(Field(fname, offs[fname], t, (int(bitpos), bits) if bits else None))
            if name in NO_FIELDS:
                fields = []         # the Store's layout differs; see STORE_SIZES
            if name not in self.sizes:      # the prediction could not lay it out, and no Store layout is given yet
                fields = []
            s = self._cache[name] = Struct(name, kind, self.sizes.get(name, 0), fields)
        return s

    @staticmethod
    def pointee_dims(t, gap):
        """resymc prints `T (*p[2])[2]` as `T* p[2][2]` (tools/pdb/layout64.py fix_array_pointers): where the x86
        gap to the next member holds fewer pointers than the dimensions say, the trailing dimensions belong to the
        pointee."""
        dims, inner = [], t
        while inner[0] == 'array':
            dims.append(inner[2])
            inner = inner[1]
        if not dims or inner[0] != 'ptr':
            return t
        for k in range(len(dims)):
            count = 1
            for d in dims[:k]:
                count *= d
            if gap == 4 * count:
                out = inner
                for d in reversed(dims[k:]):
                    out = ('ptr', ('array', out[1], d)) if out[0] == 'ptr' else ('array', out, d)
                for d in reversed(dims[:k]):
                    out = ('array', out, d)
                return out
        return t

    def sizeof(self, t):
        k = t[0]
        if k in ('int', 'float'):
            return t[1]
        if k == 'bool':
            return 1
        if k == 'enum':
            return t[2]
        if k == 'ptr':
            return 8
        if k == 'array':
            return self.sizeof(t[1]) * t[2]
        if k == 'struct':
            return self.sizes.get(t[1], 0)
        return 0
