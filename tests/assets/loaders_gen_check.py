#!/usr/bin/env python3
"""The generated readers against the reference: every zone loaded by the closures compiled at run time
(compiler.py) and by the generated Python reader (analysis/<build>/assets/loaders_gen.py, the build of the exe given:
iw5mp_ship or iw5sp_ship) must leave everything identical: the bytes read, the blocks used, the
assets and their pool copies, the script strings, the sizes the loaders gave each pointer field, the names asked for
and not found, and every 64 KiB page of memory (CRC-32, pages either engine touched).

With --rust <reader>, also the Rust reader (analysis/<build>/assets/loaders_gen.rs, built from
tools/assets/rust/iw5zone): it prints the same page hashes for a zone, which must match the Python reader's. The
generated Python reader itself is held to the Store exe's own code by tests/assets/test_translation.py.

    python3 tests/assets/loaders_gen_check.py <iw5mp_ship or iw5sp_ship exe> <zone dir> [--rust <reader binary>] [zone ...]

Also checks that the committed loaders_gen.py and loaders_gen.rs of every build are what generate.py and
generate_rust.py write now.
"""
import subprocess
import sys
import time
import zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / 'tools' / 'assets'))
sys.path.insert(0, str(ROOT / 'tools' / 'assets' / 'loaders'))
sys.path.insert(0, str(ROOT / 'tests' / 'assets'))
import load  # noqa: E402
import generate  # noqa: E402
import generate_rust  # noqa: E402
import test_zones  # noqa: E402


def pages(z):
    """CRC-32 of every page the load touched. Pages only read were created from the exe image or as zeros, so a
    page one engine created and the other did not compares as its initial contents."""
    return {p: zlib.crc32(bytes(z.mem.pages[p])) for p in z.mem.pages}


def state(z):
    return {
        'read': z.pos, 'assets': z.assets, 'linked': z.linked,
        'script strings': z.script_strings, 'field sizes': z.field_sizes, 'allocations': z.allocations,
        'missing': z.missing, 'heap': z.heap,
    }


def compare_pages(backing, a, b, what):
    """Pages either side touched; one only the other touched is compared as its initial contents."""
    def initial(p):
        init = backing(p, load.Mem.PAGE) if backing else None
        return zlib.crc32(bytes(init) if init else bytes(load.Mem.PAGE))
    bad = [p for p in sorted(set(a) | set(b))
           if (a[p] if p in a else initial(p)) != (b[p] if p in b else initial(p))]
    if bad:
        print(f'FAIL {what}: {len(bad)} pages differ, first {bad[0]:X}')
    return not bad


def up_to_date():
    ok = True
    for build in load.S.BUILDS:
        for mod in (generate, generate_rust):
            out = ROOT / 'analysis' / build / 'assets' / ('loaders_gen.py' if mod is generate else 'loaders_gen.rs')
            before = out.read_bytes() if out.exists() else b''
            argv, sys.argv = sys.argv, [mod.__file__, build]
            try:
                mod.main()
            finally:
                sys.argv = argv
            if out.read_bytes() != before:
                print(f'FAIL {out.relative_to(ROOT)} is not what {Path(mod.__file__).name} writes: regenerate it')
                ok = False
    return ok


def main():
    args = sys.argv[1:]
    rust = None
    if '--rust' in args:
        i = args.index('--rust')
        rust = args[i + 1]
        del args[i:i + 2]
    exe, dest = args[0], Path(args[1])
    failed = 0 if up_to_date() else 1
    backing = load.image(exe)
    names = args[2:] or (test_zones.DEFAULT_SP if backing.build == 'iw5sp_ship' else test_zones.DEFAULT)
    for name in names:
        path = test_zones.fetch(name, dest)
        data = test_zones.read(name, dest, backing.build)
        t0 = time.time()
        ref = load.ZoneLoad(data, backing, generated=False).run()
        t1 = time.time()
        gen = load.ZoneLoad(data, backing, generated=True).run()
        t2 = time.time()
        ok = True
        a, b = state(ref), state(gen)
        for k in a:
            if a[k] != b[k]:
                print(f'FAIL {path.name}: {k} differs')
                ok = False
        pr, pg = pages(ref), pages(gen)
        ok &= compare_pages(backing, pr, pg, f'{path.name} (generated Python)')
        line = (f'{path.name}: {len(gen.assets)} assets, {len(pg)} pages; '
                f'closures {t1 - t0:.1f} s, generated {t2 - t1:.1f} s')
        if rust:
            t3 = time.time()
            out = subprocess.run([rust, exe, str(path)], capture_output=True, text=True)
            t4 = time.time()
            if out.returncode:
                print(f'FAIL {path.name}: the Rust reader failed: {out.stderr.strip()[-400:]}')
                ok = False
            else:
                pr_ = {}
                for ln in out.stdout.splitlines():
                    if ln.startswith('page '):
                        _, p, c = ln.split()
                        pr_[int(p, 16)] = int(c, 16)
                    elif ln.startswith('assets '):
                        if int(ln.split()[1]) != len(gen.assets):
                            print(f'FAIL {path.name}: the Rust reader loaded {ln.split()[1]} assets')
                            ok = False
                ok &= compare_pages(backing, pg, pr_, f'{path.name} (Rust)')
                line += f', Rust {t4 - t3:.2f} s'
        print(('ok   ' if ok else 'FAIL ') + line)
        failed += not ok
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
