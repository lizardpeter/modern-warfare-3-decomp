"""Compile external/'s libraries for Windows x64, one DLL per test, for replay.py to run beside the Store exes."""
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "external"))
from libraries import LIBRARIES  # noqa: E402

EXTERNAL, OUT = ROOT / "external", ROOT / "build" / "library"
CC = "x86_64-w64-mingw32-gcc"
# every function stays a function of its own, with the calling convention and the arithmetic the source says
CFLAGS = ["-O1", "-w", "-std=gnu99", "-fgnu89-inline", "-fno-inline", "-ffunction-sections", "-ffp-contract=off", "-fno-builtin",
          "-fno-ipa-icf", "-fno-ipa-sra", "-fno-ipa-cp", "-fno-ipa-ra", "-mno-red-zone", "-fno-ident"]
BASES = {"zlib": 0x200000000, "libtomcrypt": 0x220000000, "stb_image": 0x240000000}
# What the exes don't link but a whole-library DLL refers to
EXTRA = {"libtomcrypt": [("src/ciphers/aes/aes.c", ["-DENCRYPT_ONLY"], ()), ("src/prngs/rng_get_bytes.c", [], ("-U__x86_64__",))]}


def run(cmd):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"{' '.join(map(str, cmd))}\n{(r.stdout + r.stderr)[-4000:]}")


def build(*names):
    """(dll, {(source file name, function): address}, {(source file name, function): (return type, argument count)},
    {data symbol: address}) of the named libraries, linked together."""
    out = OUT / names[0]
    jobs = []
    for lib in LIBRARIES:
        if lib["name"] not in names:
            continue
        src = EXTERNAL / lib["dir"]
        skip = {p for g in lib.get("skip", []) for p in src.glob(g)}
        flags = [*CFLAGS, *lib["flags"], *[f"-I{EXTERNAL / i}" for i in lib["includes"]], f"-I{src}"]
        jobs += [(p, out / lib["name"] / (str(p.relative_to(src)).replace("/", "__") + ".o"), flags)
                 for g in lib["units"] for p in sorted(src.glob(g)) if p not in skip]
        jobs += [(src / p, out / lib["name"] / ("extra__" + p.replace("/", "__") + ".o"),
                  [f for f in flags if f not in without] + more) for p, more, without in EXTRA.get(lib["name"], [])]
    for _, o, _ in jobs:
        o.parent.mkdir(parents=True, exist_ok=True)
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        list(pool.map(lambda j: run([CC, *j[2], "-aux-info", f"{j[1]}.proto", "-c", j[0], "-o", j[1]]), jobs))
    dll, lmap = out / f"{names[0]}.dll", out / f"{names[0]}.map"
    run([CC, "-shared", "-nostartfiles", "-Wl,-e,0", f"-Wl,--image-base,{BASES[names[0]]:#x}", "-Wl,--disable-dynamicbase",
         "-Wl,--export-all-symbols", "-Wl,--allow-multiple-definition", f"-Wl,-Map,{lmap}", "-o", dll, *[j[1] for j in jobs]])
    functions, prototypes = {}, {}
    text = re.sub(r"^( \.text\$\S+)\n +", r"\1 ", lmap.read_text(), flags=re.M)  # a long section name wraps
    for m in re.finditer(r"^ \.text\$(\S+) +0x([0-9a-f]+) +0x([0-9a-f]+) (\S+)\.o$", text, re.M):
        name = m[4].rsplit("/", 1)[-1]
        if int(m[3], 16) and not name.startswith("extra__"):
            functions[(name.rsplit("__", 1)[-1], m[1])] = int(m[2], 16)
    for _, o, _ in jobs:
        if o.name.startswith("extra__"):
            continue
        for line in open(f"{o}.proto"):
            m = re.match(r"/\* (.*?):\d+:[ON]F \*/ (.*?)\b(\w+) \((.*?)\); /\*", line)
            if m:
                kind = re.sub(r"\b(static|extern)\b", "", m[2]).strip()
                prototypes[(m[1].rsplit("/", 1)[-1], m[3])] = (kind, m[4].count(",") + 1)
    import pefile
    pe = pefile.PE(str(dll))
    data = {e.name.decode(): pe.OPTIONAL_HEADER.ImageBase + e.address for e in pe.DIRECTORY_ENTRY_EXPORT.symbols if e.name}
    return dll, functions, prototypes, data


def qsort_code():
    o = OUT / "qsort.o"
    OUT.mkdir(parents=True, exist_ok=True)
    run([CC, "-O1", "-fno-builtin", "-fno-tree-loop-distribute-patterns", "-c", Path(__file__).with_name("qsort.c"), "-o", o])
    run(["x86_64-w64-mingw32-objcopy", "-O", "binary", "-j", ".text", o, OUT / "qsort.bin"])
    return (OUT / "qsort.bin").read_bytes()
