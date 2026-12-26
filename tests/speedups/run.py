#!/usr/bin/env python3
"""The enhanced build's faster inner loops (P0055 to P0057) beside the Store exe's own code, both run natively: every
byte they write must be the same, on made-up models, maps and lights. Each source is the one the game DLL is built from.

    python3 tests/speedups/run.py [--bench] [-k NAME]
    python3 tests/speedups/run.py --standalone  # AVX2 kernel tests without the Store exe or a GPU

The exe comes from $IW5_ORIGINALS (default /tmp/originals), verified by hash. Needs clang++ and x86-64 Linux with AVX2.
--bench compares the original with the enhanced AVX2 code.
"""
import argparse
import hashlib
import os
import re
import subprocess
import sys
import tomllib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
OUT = ROOT / "build" / "speedups"
TESTS = {"skin": "r_model_skin", "dpvs_static": "r_dpvs_static", "light_grid": "r_light_grid"}


def image():
    """The exe as Windows would load it, written for exe.h."""
    import pefile
    spec = next(b for b in tomllib.loads((ROOT / "target.toml").read_text())["build"] if b["id"] == "iw5mp_ship")["exe"]
    exe = Path(os.environ.get("IW5_ORIGINALS", "/tmp/originals")) / "iw5mp_ship.exe"
    data = exe.read_bytes()
    if hashlib.sha256(data).hexdigest() != spec["sha256"]:
        sys.exit(f"{exe}: not the exe target.toml names")
    out = OUT / "iw5mp_ship.img"
    out.write_bytes(pefile.PE(data=data, fast_load=True).get_memory_mapped_image())
    return out


def build(name, *defines):
    source = HERE / f"{name}.cpp"
    text = source.read_text() + (ROOT / "enhanced" / "gfx_d3d" / f"{TESTS[name]}.cpp").read_text()
    # the exe's globals the source names by address, at that address
    symbols = {s: int(s[5:], 16) for s in re.findall(r"\bdata_[0-9A-F]{9}\b", text)}
    symbols["_tls_index"] = 0x14A70B798
    exe = OUT / "".join([name, *defines])
    subprocess.run(["clang++", "-std=c++17", "-O2", "-ffp-contract=off", "-fms-extensions", "-Wall", "-Wno-unused-function",
                    "-Wno-ignored-attributes", "-Wno-microsoft", "-fno-pie", "-no-pie", "-mcmodel=large", *defines,
                    f"-I{ROOT / 'include'}", f"-I{ROOT / 'enhanced' / 'include'}",
                    *(f"-Wl,--defsym={s}={a:#x}" for s, a in symbols.items()), source, "-o", exe], check=True)
    return exe


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--bench", action="store_true")
    ap.add_argument("-k", choices=TESTS)
    ap.add_argument("--standalone", action="store_true", help="only run independent AVX2 kernel checks")
    args = ap.parse_args()
    OUT.mkdir(parents=True, exist_ok=True)
    if args.standalone or (not args.bench and not args.k):
        kernels = OUT / "avx2"
        subprocess.run(["clang++", "-std=c++17", "-O2", "-ffp-contract=off", f"-I{ROOT / 'include'}",
                        f"-I{ROOT / 'enhanced' / 'include'}", HERE / "avx2.cpp", "-o", kernels], check=True)
        subprocess.run([kernels], check=True)
        if args.standalone:
            return
    exe = image()
    failed = 0
    for name in [args.k] if args.k else TESTS:
        for defines in [(), ("-DPLAIN_STORES",)] if name == "skin" else [()]:
            if args.bench and name == "skin":
                print("with the arithmetic alone:" if defines else "written to ordinary memory:", flush=True)
            failed += subprocess.run([build(name, *defines), exe, *(["bench"] if args.bench else [])]).returncode != 0
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
