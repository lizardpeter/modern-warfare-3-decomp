#!/usr/bin/env python3
"""Pair the code of two x64 builds compiled from the same source the same way (the Store's iw5mp_ship and
iw5sp_ship), starting from known pairs and following the code.

    python3 tools/match/parallel.py <exe A> <exe B> <A va>=<B va> [...] [--out pairs.tsv] [--stop A_va,...] [--within lo-hi,...]

Each seed pair of function entries is disassembled side by side (capstone), following the control flow in lockstep:
both branches of every conditional jump, jump targets (tail jumps included), and the entries of switch tables. Instructions are compared with every address
abstracted: a direct call or jump target, a RIP-relative address, a jump-table base. Equal mnemonics and equal
operands otherwise mean the two functions are the same code; then each abstracted address on one side pairs with
the one on the other (A's call target with B's, A's global with B's), and every newly paired function is walked
the same way. A pair whose shapes differ is reported with the first differing instruction; only the calls met in lockstep
before that point are paired and followed (nothing is guessed). Imports pair by name: a call through A's IAT slot for kernel32!Sleep must be a call
through B's for the same name.

The result proves, for every function reached, that B's copy is A's code with only the addresses changed, and gives
the address map from A to B (functions and globals). --stop lists A functions to pair but not walk into.

Output TSV: kind (function|code|global|import; code: an unconditional jump's target), A va, B va, status (same|differs: <reason>|stopped).
"""
import argparse
import bisect
import re
import sys

import capstone
import pefile

ADDR = re.compile(r"0x[0-9a-f]+")


class Exe:
    def __init__(self, path):
        self.pe = pefile.PE(path)
        self.base = self.pe.OPTIONAL_HEADER.ImageBase
        self.data = self.pe.get_memory_mapped_image()
        self.md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
        self.md.detail = True
        rows = sorted((e.struct.BeginAddress, e.struct.EndAddress, e.struct.UnwindData)
                      for e in self.pe.DIRECTORY_ENTRY_EXCEPTION)
        self.starts = [r[0] for r in rows]
        self.rows = rows
        self.iat = {}
        for imp in getattr(self.pe, 'DIRECTORY_ENTRY_IMPORT', []):
            for f in imp.imports:
                name = f.name.decode() if f.name else f'#{f.ordinal}'
                self.iat[f.address] = imp.dll.decode().lower() + '!' + name
        text = next(s for s in self.pe.sections if s.Name.rstrip(b'\0') == b'.text')
        self.text = (self.base + text.VirtualAddress, self.base + text.VirtualAddress + text.Misc_VirtualSize)

    def extent(self, va):
        """[start, end) of the .pdata entry starting at va (the function's main body)."""
        i = bisect.bisect_left(self.starts, va - self.base)
        if i < len(self.starts) and self.starts[i] == va - self.base:
            return va, self.base + self.rows[i][1]
        return None

    def code(self, va):
        ext = self.extent(va)
        if not ext:
            return None
        start, end = ext
        return list(self.md.disasm(self.data[start - self.base:end - self.base], start))


def shape(ins, exe):
    """(abstract text, [(kind, address)]) for one instruction."""
    refs = []
    text = ins.op_str
    for op in ins.operands:
        if op.type == capstone.x86.X86_OP_MEM:
            if op.mem.base == capstone.x86.X86_REG_RIP:
                a = ins.address + ins.size + op.mem.disp
                refs.append(('import' if a in exe.iat else 'global', a))
                text = re.sub(r"rip [+-] 0x[0-9a-f]+", "rip+A", text)
            elif op.mem.disp >= 0x1000 and exe.base + op.mem.disp < exe.base + len(exe.data) and op.mem.index:
                # a table addressed from the image base (MSVC switch tables: [base + index*4 + table RVA])
                refs.append(('table', exe.base + op.mem.disp))
                text = text.replace(hex(op.mem.disp), 'T')
    if ins.group(capstone.CS_GRP_CALL) or ins.group(capstone.CS_GRP_JUMP):
        if ins.operands and ins.operands[0].type == capstone.x86.X86_OP_IMM:
            refs.append(('code', ins.operands[0].imm))
            text = 'A'
    return f'{ins.mnemonic} {text}', refs


def insn(exe, va):
    off = va - exe.base
    return next(exe.md.disasm(exe.data[off:off + 16], va), None)


def walk(a, b, seeds, stop=(), within=None):
    """Lockstep recursive descent from each seed pair: both sides follow the same control flow, so leaf functions
    without .pdata, tail jumps and switch tables are covered without knowing function extents."""
    pairs = {}      # (kind, A) -> B
    tentative = set()   # pairs only a function that then differed gave: a later whole match may replace them
    status = {}     # A function -> status
    seen = {}       # A code address -> B code address
    todo = list(seeds)
    while todo:
        fa, fb = todo.pop()
        if fa in status:
            continue
        pairs[('function', fa)] = fb
        if fa in stop or (within and not any(lo <= fa < hi for lo, hi in within)):
            status[fa] = 'stopped'
            continue
        reason, calls, found = None, [], {}
        work = [(fa, fb)]
        bound = None
        while work and not reason:
            x, y = work.pop()
            while True:
                if x in seen:
                    if seen[x] != y:
                        reason = f'differs: {x:X} reached as both {seen[x]:X} and {y:X}'
                    break
                seen[x] = y
                ia, ib = insn(a, x), insn(b, y)
                if ia is None or ib is None:
                    reason = f'differs: undecodable at {x:X}/{y:X}'
                    break
                sa, ra = shape(ia, a)
                sb, rb = shape(ib, b)
                if sa != sb or [k for k, _ in ra] != [k for k, _ in rb]:
                    reason = f'differs at {x:X}/{y:X}: {ia.mnemonic} {ia.op_str} | {ib.mnemonic} {ib.op_str}'
                    break
                if ia.mnemonic == 'cmp' and ia.operands[1].type == capstone.x86.X86_OP_IMM:
                    bound = ia.operands[1].imm
                for (k, p), (_, q) in zip(ra, rb):
                    if k == 'import' and a.iat[p] != b.iat[q]:
                        reason = f'differs: import {a.iat[p]} | {b.iat[q]}'
                    elif k == 'table':
                        if bound is None or not 0 <= bound < 0x1000:  # the last comparison wasn't the switch's
                            reason = f'differs: table at {p:X} without a bound'
                            continue
                        for i in range(bound + 1):
                            ta = int.from_bytes(a.data[p - a.base + 4 * i:p - a.base + 4 * i + 4], 'little')
                            tb = int.from_bytes(b.data[q - b.base + 4 * i:q - b.base + 4 * i + 4], 'little')
                            work.append((a.base + ta, b.base + tb))
                        pairs[('global', p)] = q
                    elif k == 'global' or k == 'import':
                        if found.get((k, p), q) != q:
                            reason = f'differs: {p:X} paired with both {found[(k, p)]:X} and {q:X}'
                        found[(k, p)] = q
                if reason:
                    break
                code = [(p, q) for (k, p), (_, q) in zip(ra, rb) if k == 'code']
                if ia.group(capstone.CS_GRP_CALL):
                    calls += code
                elif ia.group(capstone.CS_GRP_JUMP):
                    if ia.mnemonic == 'jmp' and code and a.extent(code[0][0]) and code[0][0] != fa:
                        calls += code       # a tail jump to another function: paired and walked as one
                        break
                    work += code
                    if ia.mnemonic == 'jmp':
                        for p, q in code:   # a jump to code without .pdata (a leaf's tail jump): kept in the map
                            found[('code', p)] = q
                        break
                if ia.group(capstone.CS_GRP_RET) or ia.mnemonic in ('int3', 'ud2'):
                    break
                x, y = x + ia.size, y + ib.size
        status[fa] = reason or 'same'
        for key, q in found.items():
            if key in pairs and pairs[key] != q and key not in tentative:
                if not reason:
                    status[fa] = f'differs: {key[1]:X} paired with both {pairs[key]:X} and {q:X}'
                continue
            if key not in pairs or key in tentative:
                pairs[key] = q
                if reason:
                    tentative.add(key)
                else:
                    tentative.discard(key)
        # the calls met before a difference were met in lockstep, so they pair as surely as a whole match's
        for p, q in calls:
            if pairs.get(('function', p), q) != q:
                status[fa] = f'differs: call {p:X} paired with both {pairs[("function", p)]:X} and {q:X}'
            pairs[('function', p)] = q
            todo.append((p, q))
    return pairs, status


def find(a, b, va, candidates):
    """The one B function among `candidates` (entries of the same size, say) that is A's function at `va` with only
    its addresses changed, checked on that function alone; None unless exactly one is."""
    hits = []
    for c in candidates:
        _, st = walk(a, b, [(va, c)], within=[(va, va + 1)])
        if st.get(va) == 'same':
            hits.append(c)
    return hits[0] if len(hits) == 1 else None


def write(pairs, status, out):
    rows = []
    for (kind, x), y in sorted(pairs.items(), key=lambda kv: (kv[0][0], kv[0][1])):
        rows.append(f'{kind}\t{x:X}\t{y:X}\t{status.get(x, "") if kind == "function" else ""}')
    out.write('kind\ta\tb\tstatus\n' + '\n'.join(rows) + '\n')
    same = sum(1 for s in status.values() if s == 'same')
    stopped = sum(1 for s in status.values() if s == 'stopped')
    print(f'{len(status) - stopped} functions walked: {same} same, {len(status) - stopped - same} not; '
          f'{stopped} paired but not walked', file=sys.stderr)
    for f, s in sorted(status.items()):
        if s not in ('same', 'stopped'):
            print(f'  {f:X}: {s}', file=sys.stderr)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('a')
    ap.add_argument('b')
    ap.add_argument('seeds', nargs='+')
    ap.add_argument('--out')
    ap.add_argument('--stop', default='')
    ap.add_argument('--within', default='', help='A ranges to walk (lo-hi,...); functions outside are paired only')
    args = ap.parse_args()
    a, b = Exe(args.a), Exe(args.b)
    seeds = [tuple(int(x, 16) for x in s.split('=')) for s in args.seeds]
    stop = {int(x, 16) for x in args.stop.split(',') if x}
    within = [tuple(int(x, 16) for x in r.split('-')) for r in args.within.split(',') if r] or None
    pairs, status = walk(a, b, seeds, stop, within)
    write(pairs, status, open(args.out, 'w') if args.out else sys.stdout)


if __name__ == '__main__':
    main()
