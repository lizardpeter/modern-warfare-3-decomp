#!/usr/bin/env python3
"""Every asset of each zone views through the layouts (tools/assets/view.py) with no layout mismatch: for every
pointer field, what the loaders loaded for it is a whole number of the elements its layout gives
(docs/assets/layouts.md).

    python3 tests/assets/test_views.py <iw5mp_ship.exe> <zone dir> [zone ...]

The memory comes from the Store's own loaders in the emulator. Zones are fetched as tests/assets/test_zones.py does.
"""
import collections
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "assets"))
sys.path.insert(0, str(ROOT / "tools" / "assets" / "loaders"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import test_zones  # noqa: E402
import view  # noqa: E402


def check(exe, path):
    z = view.load_zone(exe, path, emu=True)
    v = view.View(z)
    counts, errors = collections.Counter(), collections.Counter()
    for kind, name, h, st in v.assets():
        if st is None:
            continue
        try:
            v.asset(kind, h, 64)
            counts[kind] += 1
        except Exception as e:  # a layout that reads outside loaded memory
            errors[(kind, type(e).__name__)] += 1
    return counts, errors, v.mismatches


def main():
    exe, folder = sys.argv[1], sys.argv[2]
    build = test_zones.stand_ins.build_of(Path(exe).read_bytes())
    names = sys.argv[3:] or (test_zones.DEFAULT_SP if build == "iw5sp_ship" else test_zones.DEFAULT)
    bad = 0
    for name in names:
        counts, errors, mismatches = check(exe, test_zones.fetch(name, folder))
        ok = not errors and not mismatches
        bad += not ok
        print(f"{'ok  ' if ok else 'FAIL'} {name}: {sum(counts.values())} assets viewed")
        for (kind, err), n in errors.items():
            print(f"     {n} {kind}: {err}")
        for (s, f), (size, es) in sorted(mismatches.items()):
            print(f"     {s}.{f}: {size} bytes loaded, element {es}")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
