#!/usr/bin/env python3
"""The open-source libraries' functions in the Store exes against their published source (replay.py).

    python3 tests/library/run.py [--build iw5mp_ship] [--check-records] [zlib|tomcrypt|stb_image|ode ...]

Needs mingw-w64, the exes ($IW5_ORIGINALS, default originals/), unicorn, pefile and cryptography. Writes
build/<build>/library-results.tsv. --check-records fails if records/functions.tsv says `matches` for a library function
(its src is in external/) that did not pass.
"""
import importlib
import os
import sys
import time
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from model import read_tsv  # noqa: E402

TESTS = ("zlib", "tomcrypt", "stb_image", "ode")
BUILDS = ("iw5mp_ship", "iw5sp_ship")


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    builds = (args.pop(args.index(sys.argv[sys.argv.index("--build") + 1])),) if "--build" in sys.argv else BUILDS
    failed = 0
    for build_id in builds:
        exe = Path(os.environ.get("IW5_ORIGINALS", ROOT / "originals")) / f"{build_id}.exe"
        records = [r for r in read_tsv(ROOT / "records" / "library.tsv") if r["build"] == build_id]
        passed, ran, lines = set(), set(), []
        for test in args or TESTS:
            module, start = importlib.import_module(f"test_{test}"), time.time()
            functions, address = {}, defaultdict(list)
            for r in records:
                if r["library"] in module.LIBRARIES and r["name"]:
                    va, name, file = int(r["va"], 16), r["name"], r["file"].rsplit("/", 1)[-1]
                    # the exe's descriptor calls it AES, the source the functions Rijndael
                    source = name.replace("aes_", "rijndael_") if file == "aes.c" else getattr(module, "RENAMED", {}).get(name, name)
                    functions[va] = (file, source)
                    address[name].append(va), address[f"{file}:{name}"].append(va)
            if not functions:
                continue  # not in this exe
            m = module.run(exe, build_id, functions, address)
            ran |= functions.keys()
            good = {va for va, (n, bad) in m.results.items() if n and not bad}
            passed |= good
            for va, (file, name) in sorted(functions.items()):
                n, bad = m.results.get(va, (0, []))
                verdict = "pass" if va in good else f"FAIL {bad[0]}" if bad else "not reached"
                lines.append(f"{build_id}\t{va:08X}\t{file}\t{name}\t{n}\t{verdict}")
                if verdict != "pass":
                    off = m.off.get(va) if bad else None
                    print(f"{verdict:12} {va:08X} {name} ({file}), {len(bad)} of {n}" + (f", floats within {off:.1e}" if off else ""))
            print(f"{build_id} {test}: {len(good)} of {len(functions)} functions behave as the source, "
                  f"{sum(n for n, _ in m.results.values()):,} replays, {time.time() - start:.0f} s", flush=True)
            if m.missing or m.unmodelled:
                print(f"  not in the library: {m.missing}; imports without a model: {sorted(m.unmodelled)}")
        out = ROOT / "build" / build_id
        out.mkdir(parents=True, exist_ok=True)
        (out / "library-results.tsv").write_text("build\tva\tfile\tname\treplays\tresult\n" + "\n".join(lines) + "\n")
        if "--check-records" in sys.argv:
            for r in read_tsv(ROOT / "records" / "functions.tsv"):
                va = int(r["va"], 16)
                if r["build"] == build_id and r["src"].startswith("external/") and r["status"] in ("matches", "integrated") \
                        and (va in ran or not args) and va not in passed:
                    print(f"FAIL records claim {r['status']} for {build_id}:{r['va']} without a passing test")
                    failed += 1
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
