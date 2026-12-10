#!/usr/bin/env python3
"""Names for the script tokens map entity keys are written as (docs/assets/maps.md, "Entities").

A map's entity string (map_ents) gives each key as a number: a canonical script string id (G_ParseSpawnVars,
14015D880, stores atoi(key) when it is not 0, else hashes the text with 1402916B0, which numbers new strings from
0x826A). The ids below 0x826A are fixed tokens the game's code is compiled with; their names are not in the exe as a
list. What the exe does have: the script field tables, each entry a token, the field's offset and type, and a
pointer to the scr_const slot of the next entry's name; the registration loops walk them from a first slot, calling
the field registration (multiplayer's 1402979B0, single player's 14025E380) with (kind, *slot, token, index). The
slots are filled by name at startup (`slot = SL_INIT("name")`, the scr_const initialisation: multiplayer's
140172BB0, single player's 140155B60): so each table token gets the name of its slot.

    python3 tools/assets/tokens.py <exe>      # writes analysis/<build>/assets/tokens.json

Everything is found in the build's own pseudocode, so the two builds (whose scr_const sets and field tables differ:
5 tables in multiplayer, 10 in single player) are read the same way:
- SL_INIT: the function whose result is stored for "classname" (`DAT_x = FUN_y("classname")`);
- each registration loop: `puVar2 = &first slot` (or `(undefined2 *)PTR_DAT_p` for a slot behind a pointer),
  `puVar1 = &first entry`, a call `FUN_r(kind,*puVar2,*puVar1,(... / size)...)`, the next slot read from
  `*(undefined2 **)(puVar1 + k)` (k in 4-byte units).
"""
import json
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools' / 'assets' / 'loaders'))

SL_INIT_RE = re.compile(r'_?DAT_[0-9a-f]+ = FUN_([0-9a-f]+)\("classname"\);')
FUNC_RE = re.compile(r'^// ([0-9A-F]{8,9})  \S+.*?\n(.*?)(?=^// [0-9A-F]{8,9}  |\Z)', re.S | re.M)
LOOP_RE = re.compile(
    r'puVar1 = &DAT_([0-9a-f]+);\s*puVar2 = \(undefined2 \*\)PTR_DAT_([0-9a-f]+);'
    r'|puVar2 = &DAT_([0-9a-f]+);\s*puVar1 = &DAT_([0-9a-f]+);')
CALL_RE = re.compile(r'FUN_([0-9a-f]+)\((\d),\*puVar2,\*puVar1,\([^;]*?/ (0x[0-9a-f]+)\)')
NEXT_RE = re.compile(r'puVar2 = \*\(undefined2 \*\*\)\(puVar1 \+ (\d+)\);')


def pseudocode(build):
    return sorted((ROOT / 'analysis' / build / 'pseudocode' / '_unattributed').glob('*.c'))


def sl_init(build):
    found = {int(m.group(1), 16) for f in pseudocode(build) for m in SL_INIT_RE.finditer(f.read_text())}
    if len(found) != 1:
        raise SystemExit(f'{build}: the scr_const initialiser is not one function: {sorted(map(hex, found))}')
    return found.pop()


def tables(build):
    """(first slot or ('ptr', where it is), first entry, entry size, offset of the next slot pointer), one per
    registration loop, in address order of the loop."""
    out = []
    for f in pseudocode(build):
        for m in FUNC_RE.finditer(f.read_text()):
            body = m.group(2)
            call = CALL_RE.search(body)
            if not call:
                continue
            loop, nxt = LOOP_RE.search(body), NEXT_RE.search(body)
            if not loop or not nxt:
                raise SystemExit(f'{build}: {m.group(1)} registers fields in a loop of another shape')
            if loop.group(1):
                first, entry = ('ptr', int(loop.group(2), 16)), int(loop.group(1), 16)
            else:
                first, entry = int(loop.group(3), 16), int(loop.group(4), 16)
            out.append((int(m.group(1), 16), first, entry, int(call.group(3), 16), 4 * int(nxt.group(1))))
    return [t[1:] for t in sorted(out)]


def slots(read, build):
    """scr_const slot address -> name, from every `DAT_x = SL_INIT("name")` in the pseudocode."""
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
    pat = re.compile(r'_?DAT_([0-9a-f]+) = FUN_%x\((?:"((?:[^"\\]|\\.)*)"|&DAT_([0-9a-f]+))\);' % sl_init(build))
    for f in pseudocode(build):
        for m in pat.finditer(f.read_text()):
            out[int(m.group(1), 16)] = m.group(2) if m.group(2) is not None else cstr(int(m.group(3), 16))
    return out


def tokens(read, build='iw5mp_ship'):
    names = slots(read, build)
    out = {}
    for first, base, size, nxt in tables(build):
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


def out_path(build):
    return ROOT / 'analysis' / build / 'assets' / 'tokens.json'


def main():
    import load
    exe = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / 'originals' / 'iw5mp_ship.exe')
    backing = load.image(exe)
    t = tokens(backing, backing.build)
    out = out_path(backing.build)
    out.parent.mkdir(parents=True, exist_ok=True)
    out.write_text(json.dumps({str(k): v for k, v in sorted(t.items())}, indent=1) + '\n')
    print(f'{len(t)} tokens -> {out}')


OUT = out_path('iw5mp_ship')

if __name__ == '__main__':
    main()
