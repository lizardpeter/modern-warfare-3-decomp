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
BASES = {"zlib": 0x200000000, "libtomcrypt": 0x220000000, "stb_image": 0x240000000, "ode": 0x260000000}
# What the exes don't link but a whole-library DLL refers to
EXTRA = {"libtomcrypt": [("src/ciphers/aes/aes.c", ["-DENCRYPT_ONLY"], ()), ("src/prngs/rng_get_bytes.c", [], ("-U__x86_64__",))]}


# C++ libraries (compiler="clang-msvc" in libraries.py): Microsoft's calling convention, name decoration and vtables, as the
# exes have; the C runtime's functions stay calls, which replay.py models
CLANG = ["--target=x86_64-pc-windows-msvc", "-fms-compatibility-version=19.29", "-w", "-O1", "-fno-inline", "-ffp-contract=off",
         "-fno-builtin", "-ffunction-sections", "-mno-red-zone", f"-I{ROOT / 'tools' / 'recon' / 'include'}"]
CXX = ["-std=c++17", "-fno-exceptions", "-fno-rtti", "-fno-threadsafe-statics"]


def run(cmd):
    r = subprocess.run([str(c) for c in cmd], capture_output=True, text=True)
    if r.returncode:
        sys.exit(f"{' '.join(map(str, cmd))}\n{(r.stdout + r.stderr)[-4000:]}")


def build(*names):
    """(dll, {(source file name, function): address}, {(source file name, function): (return type, argument count)},
    {data symbol: address}) of the named libraries, linked together."""
    out = OUT / names[0]
    libraries = [lib for lib in LIBRARIES if lib["name"] in names]
    if any(lib.get("compiler") == "clang-msvc" for lib in libraries):
        return build_msvc(libraries, out)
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


def undecorate(symbol):
    """(name with its class, return type or None) of a symbol of the Microsoft ABI. A C name has no type in it."""
    if not symbol.startswith("?") or symbol.startswith(("??_", "??$")):
        return symbol, None
    special = {"?0": "{0}::{0}", "?1": "{0}::~{0}"}.get(symbol[1:3])
    scopes, _, code = symbol[3 if special else 1:].partition("@@")
    scopes = scopes.split("@")
    if special:
        return special.format(scopes[0]), "void"
    kind = code[2:] if code[:1] == "Y" else code[4:]  # a member function has the qualifiers of `this` too
    kind = {"X": "void", "H": "int", "I": "unsigned", "M": "float", "_": "bool"}.get(kind[:1], "void *")
    return "::".join(reversed(scopes)), kind


def argument_counts(source):
    """{function: parameters} of a C++ file, by reading it: the replay needs no more than an upper bound per function."""
    text = re.sub(r"/\*.*?\*/|//[^\n]*", "", source.read_text(encoding="latin-1"), flags=re.S)
    kinds = {}
    for m in re.finditer(r"^((?:(?:[\w*&]+|extern \"C\")[ \t*&]+)*)((?:\w+::)*~?\w+)[ \t]*\(([^(){};]*)\)\s*(?:const\s*)?(?::[^{;]*)?\{", text, re.M):
        kinds.setdefault(m[2], (m[1].replace("static", "").replace("inline", "").replace('extern "C"', "").strip(), m[3].count(",") + 1))
    return kinds


def build_msvc(libraries, out):
    """build() for C++, linked by lld. Static functions are in the map too."""
    objects, functions, prototypes = [], {}, {}
    jobs = []
    for lib in libraries:
        src = EXTERNAL / lib["dir"]
        flags = [*CLANG, *[f"-I{EXTERNAL / i}" for i in lib["includes"]], *lib["flags"]]
        for unit in sorted({p for g in lib["units"] for p in src.glob(g)}):
            o = out / lib["name"] / (str(unit.relative_to(src)).replace("/", "__") + ".obj")
            o.parent.mkdir(parents=True, exist_ok=True)
            c = unit.suffix == ".c"
            jobs.append((unit, o, ["clang", *flags] if c else ["clang++", *CXX, *flags]))
    with ThreadPoolExecutor(os.cpu_count()) as pool:
        list(pool.map(lambda j: run([*j[2], "-c", j[0], "-o", j[1]]), jobs))
    crt = out / "crt_x64.obj"
    run(["clang", CLANG[0], "-c", ROOT / "tools" / "recon" / "crt_x64.s", "-o", crt])
    objects = [j[1] for j in jobs] + [crt]
    nm = lambda *a: subprocess.run(["llvm-nm", *a, *map(str, objects)], check=True, capture_output=True, text=True).stdout  # noqa: E731
    symbols = lambda text: {line.split()[-1] for line in text.splitlines() if line.strip() and not line.endswith(":")}  # noqa: E731
    imports = sorted(symbols(nm("--undefined-only")) - symbols(nm("--defined-only", "--extern-only")) - {"_fltused"})
    (out / "fltused.c").write_text("int _fltused = 0; void *ode_no_stream;\n")
    run(["clang", CLANG[0], "-c", out / "fltused.c", "-o", out / "fltused.obj"])
    imports = [i for i in imports if i != "ode_no_stream"]
    (out / "crt.def").write_text("LIBRARY crt.dll\nEXPORTS\n" + "".join(f"  {i}\n" for i in imports))
    run(["llvm-dlltool", "-m", "i386:x86-64", "-d", out / "crt.def", "-l", out / "crt.lib"])
    dll, lmap = out / f"{libraries[0]['name']}.dll", out / f"{libraries[0]['name']}.map"
    base = BASES[libraries[0]["name"]]
    run(["lld-link", "/dll", "/noentry", "/nodefaultlib", f"/base:{base:#x}", "/dynamicbase:no", "/opt:noref", "/opt:noicf",
         f"/map:{lmap}", f"/out:{dll}", *objects, out / "fltused.obj", out / "crt.lib"])
    counts = {j[0].name: argument_counts(j[0]) for j in jobs}
    data = {}
    for line in lmap.read_text().splitlines():
        m = re.match(r"\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{16})\s+(?:f\s+)?(?:i\s+)?(\S+)\.obj$", line)
        if not m:
            continue
        file = m[3].rsplit("__", 1)[-1]
        name, kind = undecorate(m[1])
        data.setdefault(m[1], int(m[2], 16))
        if (file, name) in functions or file not in counts:
            continue
        written, count = counts[file].get(name, ("", 4))
        functions[(file, name)] = int(m[2], 16)
        prototypes[(file, name)] = (kind or written or "void", count)
    return dll, functions, prototypes, data


def qsort_code():
    o = OUT / "qsort.o"
    OUT.mkdir(parents=True, exist_ok=True)
    run([CC, "-O1", "-fno-builtin", "-fno-tree-loop-distribute-patterns", "-c", Path(__file__).with_name("qsort.c"), "-o", o])
    run(["x86_64-w64-mingw32-objcopy", "-O", "binary", "-j", ".text", o, OUT / "qsort.bin"])
    return (OUT / "qsort.bin").read_bytes()
