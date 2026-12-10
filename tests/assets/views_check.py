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
import generate_layouts_rust  # noqa: E402
import load  # noqa: E402
import test_zones  # noqa: E402
import view  # noqa: E402


def main():
    exe, dest, rust = sys.argv[1], Path(sys.argv[2]), sys.argv[3]
    failed = 0
    before = generate_layouts_rust.OUT.read_bytes() if generate_layouts_rust.OUT.exists() else b''
    generate_layouts_rust.main()
    if generate_layouts_rust.OUT.read_bytes() != before:
        print(f'FAIL {generate_layouts_rust.OUT.relative_to(ROOT)} is not what generate_layouts_rust.py writes')
        failed += 1
    backing = load.image(exe)
    names = sys.argv[4:] or (test_zones.DEFAULT_SP if backing.build == 'iw5sp_ship' else test_zones.DEFAULT)
    for name in names:
        path = test_zones.fetch(name, dest)
        data = test_zones.read(name, dest, backing.build)
        v = view.View(load.ZoneLoad(data, backing).run())
        # streamed: one asset at a time from each side (a level's views do not fit in memory at once)
        proc = subprocess.Popen([rust, 'view', exe, str(path)], stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        ok, count = True, 0
        for kind, n, h, st in v.assets():
            if st is None:
                continue
            # a level's AI paths view to about 170 MB of JSON: each side's copy is dropped as soon as it is used
            text = json.dumps({'type': kind, 'name': n, 'data': v.asset(kind, h)}, default=str)
            a = json.loads(text)
            del text
            count += 1
            line = proc.stdout.readline()
            if not line:
                print(f'FAIL {name}: Rust stopped after {count - 1} assets')
                ok = False
                break
            b = json.loads(line)
            del line
            same = a == b
            del a, b
            if not same:
                print(f'FAIL {name}: {kind} {n} differs')
                ok = False
                break
        rest = proc.stdout.read() if ok else ''
        proc.stdout.close()
        stderr = proc.stderr.read()
        proc.wait()
        if proc.returncode:
            print(f'FAIL {name}: the Rust views failed: {stderr.strip()[-400:]}')
            ok = False
        elif rest.strip():
            print(f'FAIL {name}: {count + len(rest.splitlines())} assets from Rust, {count} from view.py')
            ok = False
        out = type('Out', (), {'stderr': stderr})
        if v.mismatches or 'layout mismatch' in out.stderr:
            print(f'FAIL {name}: layout mismatches')
            ok = False
        print(f"{'ok  ' if ok else 'FAIL'} {name}: {count} assets")
        failed += not ok
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
