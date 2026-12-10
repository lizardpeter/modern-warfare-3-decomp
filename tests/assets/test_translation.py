#!/usr/bin/env python3
"""The translated loaders (tools/assets/loaders/load.py, the decompiled C run as Python) leave memory exactly as the
Store's own loaders do (tests/assets/zone_emu.py): every block byte for byte, every linked header and its type,
the heap the sound system fills, the script strings and the names asked for from other zones
(docs/assets/loader-translation.md).

    python3 tests/assets/test_translation.py <iw5mp_ship.exe or iw5sp_ship.exe> <zone dir> [zone ...]
"""
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "assets"))
sys.path.insert(0, str(ROOT / "tools" / "assets" / "loaders"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import load  # noqa: E402
import test_zones  # noqa: E402
import zone_emu  # noqa: E402


def compare(exe, backing, name, folder):
    data = test_zones.read(name, folder, backing.build)
    t0 = time.time()
    emu = zone_emu.ZoneEmu(exe, data)
    emu.load()
    t1 = time.time()
    z = load.ZoneLoad(data, backing).run()
    t2 = time.time()
    problems = []
    if z.pos != emu.pos:
        problems.append(f"read {z.pos:#x}, the exe {emu.pos:#x}")
    for i, (base, size) in enumerate(emu.blocks):
        if i == 0 or not size:      # the temp block is rewound and reused; what matters was copied out of it
            continue
        a, b = bytes(emu.mu.mem_read(base, size)), z.mem.read(z.blocks[i], size)
        if a != b:
            k = next(j for j in range(size) if a[j] != b[j])
            problems.append(f"block {i} differs first at +{k:#x}")
    linked = [(t, h) for t, h, _ in emu.assets]
    if linked != z.linked:
        problems.append(f"linked {len(z.linked)} headers, the exe {len(linked)}")
    else:
        for t, h in linked:
            n = emu.sizes[t]
            if bytes(emu.mu.mem_read(h, n)) != z.mem.read(h, n):
                problems.append(f"header at {h:#x} (type {t}) differs")
                break
    used = emu.heap - zone_emu.HEAP
    if z.heap != emu.heap or (used and bytes(emu.mu.mem_read(zone_emu.HEAP, used)) != z.mem.read(zone_emu.HEAP, used)):
        problems.append("heap differs")
    if [s.encode("latin-1") for s in emu.strings] != z.script_strings:
        problems.append("script strings differ")
    if [(t, n.encode("latin-1")) for t, n in emu.missing] != z.missing:
        problems.append("names asked of other zones differ")
    return problems, len(linked), t1 - t0, t2 - t1


def main():
    exe, folder = sys.argv[1], sys.argv[2]
    backing = load.image(exe)
    names = sys.argv[3:] or (test_zones.DEFAULT_SP if backing.build == "iw5sp_ship" else test_zones.DEFAULT)
    bad = 0
    for name in names:
        try:
            problems, n, te, tl = compare(exe, backing, name, folder)
        except Exception as e:  # the translation stopped
            problems, n, te, tl = [f"{type(e).__name__}: {e}"], 0, 0, 0
        bad += bool(problems)
        print(f"{'FAIL' if problems else 'ok  '} {name}: {n} headers; exe {te:.0f} s, translation {tl:.0f} s")
        for p in problems:
            print(f"     {p}")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
