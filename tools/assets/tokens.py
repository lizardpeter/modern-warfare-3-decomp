#!/usr/bin/env python3
"""Names for the script tokens map entity keys are written as (docs/assets/maps.md, "Entities").

A map's entity string (map_ents) gives each key as a number: a canonical script string id (G_ParseSpawnVars,
14015D880, stores atoi(key) when it is not 0, else hashes the text with 1402916B0, which numbers new strings from
0x826A). The ids below 0x826A are fixed tokens the game's code is compiled with; their names are not in the exe as a
list. What the exe does have: the script field tables, each entry a token, the field's offset and type, and a
pointer to the scr_const slot of the next entry's name; the registration loops (14019C120-style: 1402979B0(kind,
*slot, token, index)) walk them from a first slot. The slots are filled by name at startup (`slot =
FUN_140172BB0("name")`, the scr_const initialisation): so each table token gets the name of its slot.

    python3 tools/assets/tokens.py      # writes analysis/iw5mp_ship/assets/tokens.json

The five tables (first slot, first entry, entry size, offset of the next slot's pointer), from the five calls of
1402979B0: client fields, HUD element fields, entity fields, the table behind 14056BB60, vehicle fields.
"""
import json
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools' / 'assets' / 'loaders'))
PSEUDO = ROOT / 'analysis' / 'iw5mp_ship' / 'pseudocode' / '_unattributed'
OUT = ROOT / 'analysis' / 'iw5mp_ship' / 'assets' / 'tokens.json'
SL_INIT = 0x140172BB0        # scr_const's initialiser: SL_GetString(name, 1)
TABLES = [  # (first slot or a pointer to it, first entry, entry size, offset of the next slot pointer)
    (0x142B1A8D4, 0x14047C868, 0x28, 0x20),
    (0x142B1A900, 0x14047D9D8, 0x30, 0x28),
    (0x142B1A92E, 0x140484798, 0x28, 0x20),
    (('ptr', 0x14056BB60), 0x14056BB68, 0x18, 0x10),
    (0x142B1A94A, 0x1404BCBC8, 0x28, 0x20),
]


def slots(read):
    """scr_const slot address -> name, from every `DAT_x = FUN_140172bb0("name")` in the pseudocode."""
    def cstr(a):
        out = b''
        while True:
            c = read(a, 64)
            i = c.find(b'\0')
            if i >= 0:
                return (out + c[:i]).decode('latin-1')
            out += c
            a += 64
    out = {}
    pat = re.compile(r'_?DAT_([0-9a-f]+) = FUN_%x\((?:"((?:[^"\\]|\\.)*)"|&DAT_([0-9a-f]+))\);' % SL_INIT)
    for f in sorted(PSEUDO.glob('*.c')):
        for m in pat.finditer(f.read_text()):
            out[int(m.group(1), 16)] = m.group(2) if m.group(2) is not None else cstr(int(m.group(3), 16))
    return out


def tokens(read):
    names = slots(read)
    out = {}
    for first, base, size, nxt in TABLES:
        slot = struct.unpack('<Q', read(first[1], 8))[0] if isinstance(first, tuple) else first
        e = base
        while slot:
            token = struct.unpack('<I', read(e, 4))[0]
            if slot not in names:
                raise SystemExit(f'slot {slot:X} (token {token:#x}) has no scr_const name in the pseudocode')
            out.setdefault(token, names[slot])
            slot = struct.unpack('<Q', read(e + nxt, 8))[0]
            e += size
    return out


def main():
    import load
    exe = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / 'originals' / 'iw5mp_ship.exe')
    t = tokens(load.image(exe))
    OUT.write_text(json.dumps({str(k): v for k, v in sorted(t.items())}, indent=1) + '\n')
    print(f'{len(t)} tokens -> {OUT}')


if __name__ == '__main__':
    main()
