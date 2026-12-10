#!/usr/bin/env python3
"""The Rust views (tools/assets/rust/iw5zone, `iw5zone view`) against view.py: every asset of each zone, loaded by
the generated Python reader and viewed by view.py, must give the same JSON (compared as parsed values) as the Rust
reader's view of the same zone, and neither may report a layout mismatch. Also checks that the committed
layouts_gen.rs is what generate_layouts_rust.py writes now.

    python3 tests/assets/views_check.py <iw5mp_ship exe> <zone dir> <iw5zone binary> [zone ...]
"""
import json
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools' / 'assets'))
sys.path.insert(0, str(ROOT / 'tools' / 'assets' / 'loaders'))
sys.path.insert(0, str(ROOT / 'tests' / 'assets'))
import fastfile  # noqa: E402
import generate_layouts_rust  # noqa: E402
import load  # noqa: E402
import test_zones  # noqa: E402
import view  # noqa: E402


def main():
    exe, dest, rust, names = sys.argv[1], Path(sys.argv[2]), sys.argv[3], sys.argv[4:] or test_zones.DEFAULT
    failed = 0
    before = generate_layouts_rust.OUT.read_bytes() if generate_layouts_rust.OUT.exists() else b''
    generate_layouts_rust.main()
    if generate_layouts_rust.OUT.read_bytes() != before:
        print(f'FAIL {generate_layouts_rust.OUT.relative_to(ROOT)} is not what generate_layouts_rust.py writes')
        failed += 1
    backing = load.image(exe)
    for name in names:
        path = test_zones.fetch(name, dest)
        _, data = fastfile.read_zone(path.read_bytes(), name)
        v = view.View(load.ZoneLoad(data, backing).run())
        py = []
        for kind, n, h, st in v.assets():
            if st is None:
                continue
            py.append(json.loads(json.dumps({'type': kind, 'name': n, 'data': v.asset(kind, h)}, default=str)))
        out = subprocess.run([rust, 'view', exe, str(path)], capture_output=True, text=True)
        ok = out.returncode == 0
        rs = [json.loads(ln) for ln in out.stdout.splitlines()] if ok else []
        if not ok:
            print(f'FAIL {name}: the Rust views failed: {out.stderr.strip()[-400:]}')
        elif len(rs) != len(py):
            print(f'FAIL {name}: {len(rs)} assets from Rust, {len(py)} from view.py')
            ok = False
        else:
            for a, b in zip(py, rs):
                if a != b:
                    print(f'FAIL {name}: {a["type"]} {a["name"]} differs')
                    ok = False
                    break
        if v.mismatches or 'layout mismatch' in out.stderr:
            print(f'FAIL {name}: layout mismatches')
            ok = False
        print(f"{'ok  ' if ok else 'FAIL'} {name}: {len(py)} assets")
        failed += not ok
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
