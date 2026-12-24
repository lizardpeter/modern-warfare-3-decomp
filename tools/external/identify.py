#!/usr/bin/env python3
"""Suggest which functions of a Store exe are which functions of an open-source library.

    python3 tools/external/identify.py iw5mp_ship zlib speex libtomcrypt libtommath

Compiles the library (libraries.py) with mingw-w64 and compares features that survive another compiler: the constants
and structure offsets in the code, the strings, tables and floats it loads, its calls. Pairs start from content only one
function on each side has, then spread along the call graph and through the order of the file (link-time code generation
keeps a file's functions together, by name; an archive's in the order of the source). Every pass compiles the library with
and without inlining, since the exe's compiler inlined other functions than ours.

Prints: address, name, file, how the pair was found and how alike the two are (0 to 1). It is a suggestion: what is
reviewed goes into records/library.tsv, and tests/library/ proves it by running both. Of the 62 functions the exes'
LibTomCrypt descriptor tables name independently, 5 were suggested wrong, all wrappers of a few instructions.
"""

import csv, math, os, struct, subprocess, sys
from collections import Counter, defaultdict
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import capstone
import pefile
from capstone import x86

ROOT = Path(__file__).resolve().parents[2]
EXTERNAL = ROOT / 'external'
sys.path.insert(0, str(Path(__file__).resolve().parent))
from libraries import LIBRARIES

MD = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
MD.detail = True
SP = {x86.X86_REG_RSP, x86.X86_REG_ESP}


def build(library, inline):
    """{unit: object file}"""
    src, out = EXTERNAL / library['dir'], ROOT / 'build' / 'identify' / (
        library['name'] + ('' if inline else '-noinline')
    )
    out.mkdir(parents=True, exist_ok=True)
    skip = {p for g in library.get('skip', []) for p in src.glob(g)}
    units = [p.relative_to(src).as_posix() for g in library['units'] for p in sorted(src.glob(g)) if p not in skip]
    flags = [
        '-O2',
        '-w',
        '-std=gnu89',
        '-ffunction-sections',
        '-fdata-sections',
        '-fno-merge-constants',
        '-fno-ipa-cp',
        '-fno-ipa-sra',
        '-fno-ipa-icf',
        '-fno-partial-inlining',
        '-fno-reorder-blocks-and-partition',
        '-fno-tree-vectorize',
        '-fomit-frame-pointer',
        *([] if inline else ['-fno-inline']),
        *library['flags'],
        *[f'-I{EXTERNAL / i}' for i in library['includes']],
        f'-I{src}',
    ]

    def one(unit):
        o = out / (unit.replace('/', '__') + '.o')
        subprocess.run(['x86_64-w64-mingw32-gcc', *flags, '-c', str(src / unit), '-o', str(o)], check=True)
        return unit, o

    with ThreadPoolExecutor(os.cpu_count()) as pool:
        return dict(pool.map(one, units))


class Fn:
    pass


def coff(path):
    d = Path(path).read_bytes()
    _, ns, _, so, nsy, _, _ = struct.unpack_from('<HHIIIHH', d)
    st = so + 18 * nsy

    def nm(raw):
        if raw[:4] == b'\0\0\0\0':
            o = st + struct.unpack_from('<I', raw, 4)[0]
            return d[o : d.index(b'\0', o)].decode()
        raw = raw.rstrip(b'\0').decode()
        if raw.startswith('/') and raw[1:].isdigit():
            o = st + int(raw[1:])
            return d[o : d.index(b'\0', o)].decode()
        return raw

    syms = [None] * nsy
    i = 0
    while i < nsy:
        o = so + 18 * i
        v, sec, typ, cl, aux = struct.unpack_from('<IhHBB', d, o + 8)
        syms[i] = (nm(d[o : o + 8]), v, sec, cl, typ)
        i += 1 + aux
    secs = []
    for s in range(ns):
        o = 20 + 40 * s
        _, _, size, raw, rel, _, nrel, _, fl = struct.unpack_from('<IIIIIIHHI', d, o + 8)
        secs.append(
            (
                nm(d[o : o + 8]),
                d[raw : raw + size] if raw else b'\0' * size,
                [struct.unpack_from('<IIH', d, rel + 10 * r) for r in range(nrel)],
                fl,
            )
        )
    return secs, syms


def cs(b):
    e = b.find(b'\0')
    if e >= 4 and all(32 <= c < 127 or c in (9, 10, 13) for c in b[:e]):
        return b[:e]


def datakey(mn, b):
    s = cs(b)
    if s:
        return ('s', s)
    if mn.endswith('ss'):
        return ('f', b[:4]) if len(b) >= 4 else None
    if mn.endswith('sd') or mn == 'movsd':
        return ('f', b[:8]) if len(b) >= 8 else None
    if len(b) >= 16 and len(set(b[:16])) > 3:
        return ('t', b[:16])


def insfeat(i, F):
    for op in i.operands:
        if (
            op.type == x86.X86_OP_IMM
            and i.group(capstone.CS_GRP_JUMP) == False
            and i.group(capstone.CS_GRP_CALL) == False
        ):
            v = op.imm & 0xFFFFFFFF
            if v > 8 or i.mnemonic in ('cmp',):
                F['i', v] += 1
        elif op.type == x86.X86_OP_MEM and op.mem.base not in SP and op.mem.base != x86.X86_REG_RIP and op.mem.disp:
            v = op.mem.disp & 0xFFFFFFFF
            if i.mnemonic != 'lea' or v > 16:
                F['d', v] += 1


def reffns(objs):
    out = {}
    order = 0
    for u, p in objs.items():
        secs, syms = coff(p)
        loc = {}
        for q in syms:
            if q and q[2] > 0 and q[3] == 2 or (q and q[2] > 0 and q[3] == 3 and not q[0].startswith('.')):
                loc.setdefault(q[2], []).append((q[1], q[0]))
        for k, (n, data, rels, fl) in enumerate(secs, 1):
            if not fl & 0x20 or k not in loc:
                continue
            ent = sorted(loc[k])
            for a, (v, name) in enumerate(ent):
                end = ent[a + 1][0] if a + 1 < len(ent) else len(data)
                f = Fn()
                f.name = name
                f.unit = u
                f.order = order
                order += 1
                f.F = Counter()
                f.calls = []
                f.n = 0
                f.imports = set()
                f.size = end - v
                f.ptrs = []
                R = {r[0]: (syms[r[1]], r[2]) for r in rels}
                for i in MD.disasm(data[v:end].rstrip(b'\x90'), v):
                    f.n += 1
                    insfeat(i, f.F)
                    for z in range(i.address, i.address + i.size):
                        if z in R:
                            (sn, sv, ss, cl, ty), t = R[z]
                            add = struct.unpack_from('<i', data, z)[0]
                            if t >= 5:
                                pass
                            tgt = None
                            if ss > 0:
                                if secs[ss - 1][3] & 0x20:
                                    off = sv + add
                                    e2 = [nn for vv, nn in loc.get(ss, []) if vv == off]
                                    tgt = e2[0] if e2 else (sn if not sn.startswith('.') else None)
                                else:
                                    off = sv + add + (max(0, 0))
                                    relo = {r[0] for r in secs[ss - 1][2]}
                                    if not any(off <= x < off + 16 for x in relo):
                                        key = datakey(i.mnemonic, secs[ss - 1][1][off : off + 400])
                                        if key:
                                            f.F[key] += 3 if key[0] != 'f' else 1
                            else:
                                tgt = sn
                            if tgt:
                                tgt = tgt.replace('__imp_', '')
                                (f.calls if i.mnemonic in ('call', 'jmp') else f.ptrs).append(tgt)
                key = name
                while key in out:
                    key += "'"
                f.key = key
                out[key] = f
    # static resolve: names in same unit
    byunit = defaultdict(dict)
    for k, f in out.items():
        byunit[f.unit][f.name] = k
    glob_ = {f.name: k for k, f in out.items()}
    for f in out.values():
        r = lambda n: byunit[f.unit].get(n) or glob_.get(n)
        f.ext = {c for c in f.calls if not r(c)}
        f.calls = [r(c) for c in f.calls if r(c)]
        f.ptrs = [r(c) for c in f.ptrs if r(c)]
    return out


class Exe:
    """The functions of analysis/<build>/functions.tsv with their chained .pdata parts."""

    def __init__(self, build_id):
        pe = pefile.PE(str(Path(os.environ.get('IW5_ORIGINALS', ROOT / 'originals')) / f'{build_id}.exe'))
        self.base, self.img = pe.OPTIONAL_HEADER.ImageBase, pe.get_memory_mapped_image()
        text = pe.sections[0]
        self.hi = self.base + text.VirtualAddress + text.Misc_VirtualSize
        with open(ROOT / 'analysis' / build_id / 'functions.tsv', newline='') as f:
            self.fn = sorted(
                (int(r['va'], 16), int(r['size'] or 0))
                for r in csv.DictReader(f, delimiter='\t', quoting=csv.QUOTE_NONE)
            )
        self.starts = [va for va, _ in self.fn]
        self.imp = {
            i.address: i.name.decode() if i.name else f'#{i.ordinal}'
            for d in pe.DIRECTORY_ENTRY_IMPORT
            for i in d.imports
        }
        self.parts = {}
        pdata = ROOT / 'analysis' / build_id / 'pdata.tsv'
        if pdata.is_file():
            with open(pdata, newline='') as f:
                for r in csv.DictReader(f, delimiter='\t'):
                    self.parts.setdefault(int(r['part_of'] or r['va'], 16), []).append(
                        (int(r['va'], 16), int(r['size']))
                    )

    def feats(s):
        G = {}
        nxt = s.starts[1:] + [s.hi]
        fs = set(s.starts)
        for (va, sz), e in zip(s.fn, nxt):
            F = Counter()
            calls = []
            ptrs = []
            imp = set()
            k = 0
            for a, z in sorted(s.parts.get(va) or [(va, sz or min(e - va, 4096))]):
                for i in MD.disasm(s.img[a - s.base : a - s.base + z], a):
                    k += 1
                    insfeat(i, F)
                    if i.mnemonic in ('call', 'jmp') and i.operands and i.operands[0].type == x86.X86_OP_IMM:
                        t = i.operands[0].imm
                        if i.mnemonic == 'call' or t in fs and t != va:
                            calls.append(t)
                    for op in i.operands:
                        if op.type == x86.X86_OP_MEM and op.mem.base == x86.X86_REG_RIP:
                            t = i.address + i.size + op.mem.disp
                            if t in s.imp:
                                imp.add(s.imp[t])
                            elif t in fs:
                                ptrs.append(t)
                            elif s.hi <= t < s.base + len(s.img):
                                key = datakey(i.mnemonic, s.img[t - s.base : t - s.base + 400])
                                if key:
                                    F[key] += 3 if key[0] != 'f' else 1
            G[va] = (F, calls, ptrs, imp, k)
        return G


class Matcher:
    def __init__(s, ref, G, exe):
        s.R = ref
        s.G = G
        s.x = exe
        df = Counter()
        for g in G.values():
            for k in g[0]:
                df[k] += 1
        N = len(G)
        s.w = lambda k: math.log((N + 1) / (df.get(k, 0) + 1)) / math.log(N + 1) if k[0] != 'x' else 1
        s.df = df
        s.m = {}
        s.inv = {}
        s.why = {}
        s.idx = {va: i for i, va in enumerate(sorted(G))}
        s.vas = sorted(G)

    def sim(s, f, va):
        F = f.F
        g = s.G[va]
        H = g[0]
        a = b = 0
        for k in F.keys() | H.keys():
            w = s.w(k)
            x, y = min(F.get(k, 0), 3), min(H.get(k, 0), 3)
            a += w * min(x, y)
            b += w * max(x, y)
        cont = a / b if b else None
        r = min(f.n, g[4]) / max(f.n, g[4], 1)
        # call agreement
        fc = {c for c in f.calls if c in s.m}
        gc = set(g[1])
        hit = sum(s.m[c] in gc for c in fc)
        gk = {c for c in gc if c in s.inv}
        bad = sum(s.inv[c] not in f.calls for c in gk)
        tot = max(len(fc), 1)
        call = (hit - bad * 0.5) / tot if fc or gk else None
        parts = [(cont if cont is not None else 0.5, 3 if b > 1 else 1), (r, 1)]
        if call is not None:
            parts.append((max(call, 0), 2))
        parts.append(
            (
                1
                - abs(len(f.calls) + len(f.ext) - len(g[1]) - len(g[3]))
                / max(len(f.calls) + len(f.ext), len(g[1]) + len(g[3]), 1),
                1,
            )
        )
        return sum(p * w for p, w in parts) / sum(w for _, w in parts)

    def put(s, k, va, why, sc):
        s.m[k] = va
        s.inv[va] = k
        s.why[k] = (why, round(sc, 2))

    def seeds(s, th=0.55):
        users = defaultdict(set)
        for va, g in s.G.items():
            for k in g[0]:
                if k[0] in 'st':
                    users[k].add(va)
        ru = defaultdict(set)
        for n, f in s.R.items():
            for k in f.F:
                if k[0] in 'st':
                    ru[k].add(n)
        cand = defaultdict(Counter)
        for k, ns in ru.items():
            if k in users and len(users[k]) <= 6 and len(ns) <= 6:
                for n in ns:
                    for va in users[k]:
                        cand[n][va] += 1
        s.accept([(n, va) for n in cand for va in cand[n]], 'data', th, 0.08)

    def rare(s, th=0.68, margin=0.12):
        inv = defaultdict(list)
        for va, g in s.G.items():
            for k in g[0]:
                if s.df[k] <= 250:
                    inv[k].append(va)
        pairs = []
        for n, f in s.R.items():
            if n in s.m or f.n < 12:
                continue
            c = Counter()
            for k in f.F:
                for va in inv.get(k, ()):
                    c[va] += s.w(k)
            for va, q in c.most_common(25):
                if q > 0.9:
                    pairs.append((n, va))
        return s.accept(pairs, 'content', th, margin)

    def accept(s, pairs, why, th, margin):
        sc = defaultdict(list)
        inv = defaultdict(list)
        for n, va in set(pairs):
            if n in s.m or va in s.inv or va not in s.G or (n, va) in s.banned:
                continue
            q = s.sim(s.R[n], va)
            sc[n].append((q, va))
            inv[va].append((q, n))
        got = 0
        for n, l in sorted(sc.items(), key=lambda kv: -max(kv[1])[0]):
            l.sort(reverse=True)
            q, va = l[0]
            if q < th or (len(l) > 1 and q - l[1][0] < margin):
                continue
            v = sorted(inv[va], reverse=True)
            if v[0][1] != n or (len(v) > 1 and v[0][0] - v[1][0] < margin):
                continue
            if n in s.m or va in s.inv:
                continue
            s.put(n, va, why, q)
            got += 1
        return got

    def step(s, th, margin):
        pairs = []
        by = defaultdict(list)
        for n, f in s.R.items():
            by[f.unit].append((f.order, n))
        for u in by:
            by[u] = [n for _, n in sorted(by[u])]
        callers = defaultdict(set)
        for va, g in s.G.items():
            for c in g[1] + g[2]:
                callers[c].add(va)
        rc = defaultdict(set)
        for n, f in s.R.items():
            for c in f.calls + f.ptrs:
                rc[c].add(n)
        for n, va in s.m.items():
            f = s.R[n]
            g = s.G[va]
            for a in set(f.calls + f.ptrs):
                for b in set(g[1] + g[2]):
                    pairs.append((a, b))
                for a2 in set(s.R[a].calls):  # callee inlined in exe
                    for b in set(g[1]):
                        pairs.append((a2, b))
            for a in rc[n]:
                if len(callers[va]) < 60:
                    for b in callers[va]:
                        pairs.append((a, b))
        for u, l in list(by.items()) + [(u, sorted(l, key=lambda n: (n.lower()))) for u, l in by.items()]:
            known = [(i, s.idx[s.m[n]]) for i, n in enumerate(l) if n in s.m]
            for i, j in known:
                for di in range(-3, 4):
                    for dj in range(-4, 5):
                        if di * dj > 0 and 0 <= i + di < len(l) and 0 <= j + dj < len(s.vas):
                            pairs.append((l[i + di], s.vas[j + dj]))
        return s.accept(pairs, 'graph/order', th, margin)

    def prune(s, gap=0x3000):
        while True:
            vs = sorted(s.inv)
            bad = []
            for i, va in enumerate(vs):
                near = min([abs(va - vs[j]) for j in (i - 1, i + 1) if 0 <= j < len(vs)] or [1 << 40])
                if near > gap and s.why[s.inv[va]][1] < 0.8:
                    bad.append(va)
            for va in bad:
                n = s.inv.pop(va)
                del s.m[n]
                del s.why[n]
                s.banned.add((n, va))
            if not bad:
                break

    banned = set()

    def align(s, floor=0.3):
        '''fill the gaps between anchors of one unit, whose functions keep their order'''
        got = 0
        by = defaultdict(list)
        for n, f in s.R.items():
            by[f.unit].append(n)
        for u, l in by.items():
            l = sorted(l, key=lambda n: (n.lower(), n))
            anch = [(i, s.idx[s.m[n]]) for i, n in enumerate(l) if n in s.m]
            # longest increasing chain
            best = []
            for i, j in anch:
                c = max((b for b in best if b[-1][1] < j), key=len, default=[])
                best.append(c + [(i, j)])
            ch = max(best, key=len, default=[])
            if len(ch) < 1:
                continue
            i0, j0 = ch[0]
            i1, j1 = ch[-1]
            ch = [(-1, max(j0 - i0 * 2 - 3, -1))] + ch + [(len(l), min(j1 + (len(l) - i1) * 2 + 2, len(s.vas)))]
            for (a, b), (c, d) in zip(ch, ch[1:]):
                A = [n for n in l[a + 1 : c] if n not in s.m]
                Bv = [v for v in s.vas[b + 1 : d]]
                k = [q for q, v in enumerate(Bv) if v in s.inv and s.R[s.inv[v]].unit != u]
                if k and a == -1:
                    Bv = Bv[k[-1] + 1 :]
                elif k:
                    Bv = Bv[: k[0]]
                Bv = [v for v in Bv if v not in s.inv]
                if not A or not Bv:
                    continue
                S = [[s.sim(s.R[n], v) - floor for v in Bv] for n in A]
                T = [[0] * (len(Bv) + 1) for _ in range(len(A) + 1)]
                for x in range(len(A)):
                    for y in range(len(Bv)):
                        T[x + 1][y + 1] = max(T[x][y + 1], T[x + 1][y], T[x][y] + S[x][y])
                x, y = len(A), len(Bv)
                while x and y:
                    if T[x][y] == T[x - 1][y]:
                        x -= 1
                    elif T[x][y] == T[x][y - 1]:
                        y -= 1
                    else:
                        x -= 1
                        y -= 1
                        s.put(A[x], Bv[y], 'gap', S[x][y] + floor)
                        got += 1
        return got

    def run(s):
        s.seeds()
        s.rare()
        s.prune()
        for th, mg in ((0.75, 0.1), (0.65, 0.08), (0.55, 0.08), (0.5, 0.05)):
            while s.step(th, mg):
                pass
            s.prune()
        while s.step(0.5, 0.05):
            pass
        s.prune()
        for _ in range(4):
            a = s.align(0.42)
            while s.step(0.5, 0.05):
                pass
            if not a:
                break
        s.prune()


def load(libraries, inline):
    """{key: function} of several libraries, calls between them included."""
    out, order = {}, 0
    for library in libraries:
        for key, f in reffns(build(library, inline)).items():
            while key in out:
                key += "'"
            f.order += order
            f.unit = library['name'] + '/' + f.unit
            out[key] = f
        order += 100000
    by_name = {}
    for key, f in out.items():
        by_name.setdefault(f.name, key)
    for f in out.values():
        f.calls += [by_name[c] for c in f.ext if c in by_name]
        f.ext = {c for c in f.ext if c not in by_name}
    return out


def main():
    build_id, names = sys.argv[1], sys.argv[2:]
    libraries = [lib for lib in LIBRARIES if lib['name'] in names]
    exe = Exe(build_id)
    features, found, why = exe.feats(), {}, {}
    for inline in (True, False, True, False):
        functions = load(libraries, inline)
        m = Matcher(functions, features, exe)
        keys = {(f.unit, f.name): key for key, f in functions.items()}
        for name, va in found.items():
            if name in keys and va not in m.inv:
                m.put(keys[name], va, *why[name])
        m.run()
        for key, va in m.m.items():
            name = (functions[key].unit, functions[key].name)
            if name not in found and va not in found.values():
                found[name], why[name] = va, m.why[key]
    for (unit, name), va in sorted(found.items(), key=lambda kv: kv[1]):
        print(f'{va:08X}  {name:36} {unit:60} {why[unit, name][0]} {why[unit, name][1]}')
    print(f'{len(found)} functions')


if __name__ == '__main__':
    main()
