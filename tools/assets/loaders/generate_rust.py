#!/usr/bin/env python3
"""Generate the zone reader as Rust from the decompiled loaders (docs/assets/loader-translation.md).

    python3 tools/assets/loaders/generate_rust.py [build]   -> analysis/<build>/assets/loaders_gen.rs

build: iw5mp_ship (default) or iw5sp_ship (generate.use_build).

The same typed reading of Ghidra's C as generate.py (the Python reader), written out as Rust for the Forge importer
(lizardpeter/Rust-test). Values follow the Python reader exactly: integers are i128 (wide enough for every C type
Ghidra uses, so wrapping to a type's width gives the same bits Python's unbounded integers do), floats f64. Every
generated function has the shape `fn(r: &Rt, a: &[i128]) -> Res`; `Rt` (tools/assets/rust/iw5zone/src/rt.rs, which
the importer copies with this file) supplies memory, the stack pointer, string constants, indirect calls and the
stand-ins (hooks). Ported from lizardpeter/black-ops-2-decomp (itself from modern-warfare-2019-decomp).
"""
import re
import sys
from pathlib import Path

from pycparser import c_ast

sys.path.insert(0, str(Path(__file__).resolve().parent))
from c_model import GLOBAL_RE, gaddr, sizeof, ptr, ctype, I8, I32, I64, U8, U64, VOID  # noqa: E402
from compiler import promote, common, decay, isptr  # noqa: E402
import generate  # noqa: E402
import stand_ins  # noqa: E402
from generate import Gen, Program  # noqa: E402

ROOT = Path(__file__).resolve().parents[3]
OUT = ROOT / 'analysis' / 'iw5mp_ship' / 'assets' / 'loaders_gen.rs'


def use_build(build='iw5mp_ship'):
    global OUT
    generate.use_build(build)
    OUT = ROOT / 'analysis' / build / 'assets' / 'loaders_gen.rs'
M64 = 0xFFFFFFFFFFFFFFFF


def lit(n):
    return f'{hex(n) if n > 9 else n}_i128' if n >= 0 else f'(-{lit(-n)})'


def isf(t):
    return t[0] == 'f'


def W(t, code):
    """An integer expression wrapped to type t (generate.W)."""
    if t[0] == 'i':
        if t[2]:
            return f's({code}, {8 * t[1]})'
        return f'(({code}) & {lit((1 << (8 * t[1])) - 1)})'
    if t[0] in ('p', 'fn'):
        return f'(({code}) & {lit(M64)})'
    return code


def to_int(t, code):
    """Code of type t as an integer expression (Python int())."""
    return f'(({code}) as i128)' if isf(t) else code


def to_float(t, code):
    return code if isf(t) else f'(({code}) as f64)'


def ld(t, a):
    if t[0] == 'i':
        return f'r.ld({a}, {t[1]}, {"true" if t[2] else "false"})'
    if t[0] in ('p', 'fn'):
        return f'r.ld({a}, 8, false)'
    if t[0] == 'f':
        return f'r.ldf({a}, {t[1]})'
    if t[0] == 'v':
        return f'r.ld({a}, 1, false)'
    raise TypeError(t)


def st(t, a, v):
    if t[0] == 'i':
        return f'r.st({a}, {t[1]}, {v});'
    if t[0] in ('p', 'fn'):
        return f'r.st({a}, 8, {v});'
    if t[0] == 'f':
        return f'r.stf({a}, {t[1]}, {v});'
    if t[0] == 'v':
        return f'r.st({a}, 1, {v});'
    raise TypeError(t)


def rbytes(b):
    return 'b"' + ''.join(f'\\x{c:02x}' for c in b) + '"'


class RustGen(Gen):
    """One function, as Rust. Reuses Gen's analysis (which locals live in memory, whether the function needs the
    block-by-block form)."""

    def var(self, name):
        if name in self.slots:
            t = self.slots[name]
            if t[0] == 'fn':
                t = U64
            v = 'v_' + name
            return t, v, (lambda c: f'{v} = {c};'), None, v
        if name in self.mems:
            o, t = self.mems[name]
            addr = f'(fb - {lit(o)})'
        elif GLOBAL_RE.match(name):
            a = gaddr(name)
            t = self.f.gtypes.get(name) or (U64 if self.sized_by_access(name) else self.G.recorded.get(a, U64))
            addr = lit(a)
        else:
            return self.unrunnable(f'name {name} in {self.f.va:X}')
        if t[0] == 'a':
            return decay(t), addr, None, addr, None
        return t, ld(t, addr), (lambda c, t=t, addr=addr: st(t, addr, c)), addr, None

    def unrunnable(self, what):
        """generate.Gen.unrunnable, as Rust: an error if it is actually run."""
        code = f'r.fail("{what}")?'
        return U64, code, (lambda c: f'let _ = {code};'), None, None

    def lvalue(self, e):
        if isinstance(e, c_ast.ID):
            return self.var(e.name)
        if isinstance(e, c_ast.StructRef) and e.type == '.':
            m = re.fullmatch(r'_(\d+)_(\d+)_', e.field.name)
            if not m:
                return self.unrunnable(f'field {e.field.name} in {self.f.va:X}')
            k, n = int(m.group(1)), int(m.group(2))
            bt, bld, bst, baddr, bslot = self.lvalue(e.name)
            t = ('i', n, False)
            mask, sh = (1 << (8 * n)) - 1, 8 * k
            if baddr is not None:
                addr = f'({baddr} + {lit(k)})'
                return t, ld(t, addr), (lambda c: st(t, addr, c)), addr, None
            load = f'(({bld} >> {sh}) & {lit(mask)})'
            keep = lit(~(mask << sh) & ((1 << 80) - 1))
            return t, load, (lambda c: bst(W(bt, f'({bld} & {keep}) | (wshl(({c}) & {lit(mask)}, {sh}))'))), None, None
        if isinstance(e, c_ast.Cast):
            return self.lvalue(e.expr)
        if isinstance(e, c_ast.UnaryOp) and e.op == '*':
            pt, pc = self.expr(e.expr)
            t = pt[1] if pt[0] == 'p' else U8
            if t[0] == 'v':
                t = U8
            addr = to_int(pt, pc)
        elif isinstance(e, c_ast.ArrayRef):
            bt, bc = self.expr(e.name)
            it, ic = self.expr(e.subscript)
            t = bt[1] if bt[0] == 'p' else U8
            if t[0] == 'v':
                t = U8
            addr = f'(wadd({bc}, wmul({to_int(it, ic)}, {lit(sizeof(t))})) & {lit(M64)})'
        else:
            raise NotImplementedError(f'lvalue {type(e).__name__}')
        if t[0] == 'a':
            return decay(t), addr, None, addr, None
        if not re.fullmatch(r'[\w.()+\- ]*', addr) or len(addr) > 60:
            a = self.t()
            return t, ld(t, a), (lambda c, a=a: st(t, a, c)), a, ('addr', a, addr)
        return t, ld(t, addr), (lambda c: st(t, addr, c)), addr, None

    # ---------------- expressions: (type, Rust code) ----------------
    def assign_code(self, lv, rhs, as_expr):
        rt, rc = rhs
        if isinstance(lv, c_ast.ID) and self.sized_by_access(lv.name) and lv.name not in self.f.decl_globals:
            self.f.gtypes[lv.name] = decay(rt) if rt[0] != 'fn' else U64
        t, load, store, addr, extra = self.lvalue(lv)
        if isf(t):
            val = to_float(rt, rc)
        else:
            val = W(t, to_int(rt, rc))
        pre = []
        if isinstance(extra, tuple) and extra[0] == 'addr':
            pre.append(f'let {extra[1]} = {extra[2]};')
        v = self.t()
        return t, pre + [f'let {v} = {val};', store(v)], v

    def expr(self, e):
        if isinstance(e, c_ast.Constant):
            return self.const(e)
        if isinstance(e, c_ast.ID):
            n = e.name
            if n.startswith(('FUN_', 'LAB_', 'thunk_FUN_')):
                return ('fn', U64), lit(int(n.split('_')[-1], 16))
            if n in ('true', 'false'):
                return U8, '1_i128' if n == 'true' else '0_i128'
            t, load, _, _, _ = self.var(n)
            return t, load
        if isinstance(e, c_ast.Cast):
            t, c = self.expr(e.expr)
            to = ctype(e.to_type)
            if isf(to):
                return to, to_float(t, c)
            return to, W(to, to_int(t, c))
        if isinstance(e, c_ast.Assignment):
            if e.op == '=':
                t, lines, v = self.assign_code(e.lvalue, self.expr(e.rvalue), True)
            else:
                t0 = self.lvalue(e.lvalue)[0]
                r = self.arith(e.op[:-1], self.expr(e.lvalue), self.expr(e.rvalue))
                t, lines, v = self.assign_code(e.lvalue, r, True)
                t = t0
            return t, self.inline(lines, v)
        if isinstance(e, (c_ast.ArrayRef, c_ast.StructRef)):
            t, load, _, _, extra = self.lvalue(e)
            if isinstance(extra, tuple) and extra[0] == 'addr':
                return t, f'{{ let {extra[1]} = {extra[2]}; {load} }}'
            return t, load
        if isinstance(e, c_ast.UnaryOp):
            return self.unary(e)
        if isinstance(e, c_ast.BinaryOp):
            return self.binary(e)
        if isinstance(e, c_ast.FuncCall):
            return self.funccall(e)
        if isinstance(e, c_ast.TernaryOp):
            c = self.cond(e.cond)
            tt, tc = self.expr(e.iftrue)
            ft, fc = self.expr(e.iffalse)
            fc = to_float(ft, fc) if isf(tt) else to_int(ft, fc)
            return tt, f'(if {c} {{ {tc} }} else {{ {fc} }})'
        if isinstance(e, c_ast.ExprList):
            parts = [self.expr(x) for x in e.exprs]
            return parts[-1][0], '{ ' + ' '.join(f'let _ = {c};' for _, c in parts[:-1]) + f' {parts[-1][1]} }}'
        raise NotImplementedError(f'expr {type(e).__name__} in {self.f.va:X}')

    @staticmethod
    def inline(lines, v):
        return '{ ' + ' '.join(lines) + f' {v} }}'

    def cond(self, e):
        t, c = self.expr(e)
        return f'(({c}) != 0.0)' if isf(t) else f'(({c}) != 0)'

    def const(self, e):
        if e.type == 'string':
            s = bytes(e.value[1:-1], 'latin-1').decode('unicode_escape').encode('latin-1') + b'\0'
            return ptr(I8), f'r.cstring({rbytes(s)})'
        if e.type == 'char':
            return I8, lit(ord(bytes(e.value[1:-1], 'latin-1').decode('unicode_escape')))
        v = e.value.lower()
        if e.type in ('float', 'double'):
            return ('f', 4 if v.endswith('f') else 8), f'({float(v.rstrip("f"))!r}_f64)'
        unsigned = 'u' in v
        n = int(v.rstrip('ul'), 0)
        if n < (1 << 31) and not unsigned:
            t = I32
        elif n < (1 << 32):
            t = ('i', 4, False) if unsigned or n >= (1 << 31) else I32
        else:
            t = U64 if unsigned or n >= (1 << 63) else I64
        return t, lit(n)

    def unary(self, e):
        op = e.op
        if op == '*':
            t, load, _, _, extra = self.lvalue(e)
            if isinstance(extra, tuple) and extra[0] == 'addr':
                return t, f'{{ let {extra[1]} = {extra[2]}; {load} }}'
            return t, load
        if op == '&':
            if isinstance(e.expr, c_ast.ID) and e.expr.name.startswith(('FUN_', 'LAB_')):
                return ('fn', U64), lit(int(e.expr.name.split('_')[-1], 16))
            if isinstance(e.expr, c_ast.ID) and e.expr.name in self.mems and self.mems[e.expr.name][1][0] == 'a':
                o, t = self.mems[e.expr.name]
                return ptr(t), f'(fb - {lit(o)})'
            t, load, _, addr, extra = self.lvalue(e.expr)
            if addr is None and load.startswith('r.fail('):
                return ptr(t), load
            if addr is None:
                raise NotImplementedError(f'& of a register local in {self.f.va:X}')
            if isinstance(extra, tuple) and extra[0] == 'addr':
                return ptr(t), extra[2]
            return ptr(t), addr
        if op == 'sizeof':
            return U64, lit(sizeof(ctype(e.expr) if isinstance(e.expr, c_ast.Typename) else self.expr(e.expr)[0]))
        if op in ('p++', 'p--', '++', '--'):
            t, load, store, addr, extra = self.lvalue(e.expr)
            step = (sizeof(t[1]) if t[0] == 'p' else 1) * (1 if '+' in op else -1)
            old, new = self.t(), self.t()
            lines = []
            if isinstance(extra, tuple) and extra[0] == 'addr':
                lines.append(f'let {extra[1]} = {extra[2]};')
            if isf(t):
                lines += [f'let {old} = {load};', f'let {new} = {old} + ({float(step)!r}_f64);', store(new)]
            else:
                lines += [f'let {old} = {load};', f'let {new} = {W(t, f"wadd({old}, {lit(step)})")};', store(new)]
            return t, self.inline(lines, old if op.startswith('p') else new)
        t, c = self.expr(e.expr)
        if op == '-':
            if isf(t):
                return t, f'(-({c}))'
            t = promote(decay(t))
            return t, W(t, f'wneg({c})')
        if op == '~':
            t = promote(t)
            return t, W(t, f'(!({c}))')
        if op == '!':
            return I32, f'(if {self.cond(e.expr)} {{ 0_i128 }} else {{ 1_i128 }})'
        if op == '+':
            return t, c
        raise NotImplementedError(op)

    def arith(self, op, x, y):
        (xt, xc), (yt, yc) = x, y
        xt, yt = decay(xt), decay(yt)
        if op in ('+', '-') and isptr(xt) and yt[0] == 'i':
            es = sizeof(xt[1]) if xt[0] == 'p' else 1
            s = es if op == '+' else -es
            return xt, f'(wadd({xc}, wmul({yc}, {lit(s)})) & {lit(M64)})'
        if op == '+' and xt[0] == 'i' and isptr(yt):
            return yt, f'(wadd({yc}, wmul({xc}, {lit(sizeof(yt[1]))})) & {lit(M64)})'
        if op == '-' and isptr(xt) and isptr(yt):
            return I64, f'fdiv({W(I64, f"wsub({xc}, {yc})")}, {lit(sizeof(xt[1]))})'
        if isptr(xt):
            xt = U64
        if isptr(yt):
            yt = U64
        if op in ('<<', '>>'):
            t = promote(xt)
            mask = 63 if t[1] == 8 else 31
            n = f'((({to_int(yt, yc)}) & {mask}) as u32)'
            if op == '<<':
                return t, W(t, f'wshl({to_int(xt, xc)}, {n})')
            return t, W(t, f'({W(t, to_int(xt, xc))} >> {n})')
        t = common(xt, yt)
        if isf(t):
            return t, f'({to_float(xt, xc)} {op} {to_float(yt, yc)})'
        xc, yc = to_int(xt, xc), to_int(yt, yc)
        if op == '+':
            return t, W(t, f'wadd({xc}, {yc})')
        if op == '-':
            return t, W(t, f'wsub({xc}, {yc})')
        if op in ('&', '|', '^'):
            return t, W(t, f'({xc}) {op} ({yc})')
        if op == '*':
            return t, W(t, f'wmul({W(t, xc)}, {W(t, yc)})')
        if op == '/':
            if t[2]:
                return t, f'sdiv({W(t, xc)}, {W(t, yc)}, {8 * t[1]})'
            return t, f'fdiv({W(t, xc)}, {W(t, yc)})'
        if op == '%':
            if t[2]:
                return t, f'smod({W(t, xc)}, {W(t, yc)}, {8 * t[1]})'
            return t, f'fmod({W(t, xc)}, {W(t, yc)})'
        raise NotImplementedError(op)

    def binary(self, e):
        op = e.op
        if op == '&&':
            return I32, f'(if {self.cond(e.left)} && {self.cond(e.right)} {{ 1_i128 }} else {{ 0_i128 }})'
        if op == '||':
            return I32, f'(if {self.cond(e.left)} || {self.cond(e.right)} {{ 1_i128 }} else {{ 0_i128 }})'
        x, y = self.expr(e.left), self.expr(e.right)
        if op in ('==', '!=', '<', '>', '<=', '>='):
            (xt, xc), (yt, yc) = x, y
            t = U64 if isptr(xt) or isptr(yt) else common(xt, yt)
            if isf(t):
                xc, yc = to_float(xt, xc), to_float(yt, yc)
            else:
                xc, yc = W(t, to_int(xt, xc)), W(t, to_int(yt, yc))
            return I32, f'(if ({xc}) {op} ({yc}) {{ 1_i128 }} else {{ 0_i128 }})'
        return self.arith(op, x, y)

    def funccall(self, e):
        name = e.name
        args = [self.expr(a) for a in (e.args.exprs if e.args else [])]
        acs = [to_int(t, c) for t, c in args]
        if isinstance(name, c_ast.ID) and name.name in ('memset', 'memcpy', 'memmove'):
            d, s, n = acs
            if name.name == 'memset':
                return ptr(VOID), f'r.memset({d}, {s}, {n})'
            return ptr(VOID), f'r.memcpy({d}, {s}, {n})'
        if isinstance(name, c_ast.ID) and name.name == 'POPCOUNT':
            return I32, f'((({acs[0]}) & {lit(M64)}).count_ones() as i128)'
        if isinstance(name, c_ast.ID):
            m = re.fullmatch(r'(CONCAT|SUB|ZEXT|SEXT)(\d)(\d+)', name.name)
            if m:
                kind, x, y = m.group(1), int(m.group(2)), int(m.group(3))
                cs = acs
                if kind == 'CONCAT':
                    return ('i', x + y, False), (f'(wshl(({cs[0]}) & {lit((1 << (8 * x)) - 1)}, {8 * y}) | '
                                                 f'(({cs[1]}) & {lit((1 << (8 * y)) - 1)}))')
                if kind == 'SUB':
                    return ('i', y, False), f'((({cs[0]}) >> ((8 * ({cs[1]})) as u32)) & {lit((1 << (8 * y)) - 1)})'
                if kind == 'ZEXT':
                    return ('i', y, False), f'(({cs[0]}) & {lit((1 << (8 * x)) - 1)})'
                h = 1 << (8 * x - 1)
                return ('i', y, True), W(('i', y, True), f'wsub((({cs[0]}) & {lit((1 << (8 * x)) - 1)}) ^ {lit(h)}, {lit(h)})')
        if isinstance(name, c_ast.ID) and name.name in generate.NAME_HOOKS:
            # an imported function called by name (EnterCriticalSection, qsort): its stand-in, keyed by name
            return U64, f'r.hook_name("{name.name}", &[' + ', '.join(acs) + '])?'
        target = None
        if isinstance(name, c_ast.ID) and name.name.startswith(('FUN_', 'thunk_FUN_')):
            target = int(name.name.split('_')[-1], 16)
        rt = U64
        if target is not None and target not in self.G.hooked and self.G.parsed(target) is not None:
            rt = self.G.parsed(target).ret
            if rt == VOID or rt[0] == 'fn':
                rt = U64
        argl = '&[' + ', '.join(acs) + ']'
        if target is not None:
            self.G.want(target)
            if target in self.G.hooked:
                call = f'r.hook({lit(target)}, {argl})?'
            elif not self.G.translated(target):
                call = f'r.untranslated({lit(target)})?'
            else:
                call = f'f_{target:X}(r, {argl})?'
        else:
            tt, tc = self.expr(name)
            call = f'r.call({to_int(tt, tc)}, {argl})?'
        if isf(rt):
            return rt, f'f64::from_bits(({call}) as u64)'
        return rt, call

    # ---------------- statements ----------------
    def lines_of_expr_stmt(self, e):
        if isinstance(e, c_ast.Assignment):
            if e.op == '=':
                _, lines, _ = self.assign_code(e.lvalue, self.expr(e.rvalue), False)
            else:
                r = self.arith(e.op[:-1], self.expr(e.lvalue), self.expr(e.rvalue))
                _, lines, _ = self.assign_code(e.lvalue, r, False)
            return lines
        t, c = self.expr(e)
        return [f'let _ = {c};']

    def ret(self, code_t):
        """`return` from the body block, wrapped to the function's return type."""
        t, c = code_t
        r = self.f.ret
        if isf(r):
            return f'break \'body (f64::to_bits({to_float(t, c)}) as i128);'
        if r[0] in ('i', 'p'):
            return f'break \'body {W(r, to_int(t, c))};'
        return f'break \'body {to_int(t, c)};'

    def emit_struct(self, n, ind, out):
        p = '    ' * ind
        if n is None or isinstance(n, c_ast.EmptyStatement):
            return
        if isinstance(n, c_ast.Compound):
            for it in n.block_items or []:
                self.emit_struct(it, ind, out)
            return
        if isinstance(n, c_ast.Decl):
            if n.init is not None:
                _, lines, _ = self.assign_code(c_ast.ID(n.name), self.expr(n.init), False)
                out += [p + ln for ln in lines]
            return
        if isinstance(n, c_ast.Label):
            return self.emit_struct(n.stmt, ind, out)
        if isinstance(n, c_ast.If):
            out.append(f'{p}if {self.cond(n.cond)} {{')
            self.emit_struct(n.iftrue, ind + 1, out)
            if n.iffalse is not None:
                out.append(f'{p}}} else {{')
                self.emit_struct(n.iffalse, ind + 1, out)
            out.append(f'{p}}}')
            return
        if isinstance(n, (c_ast.While, c_ast.DoWhile, c_ast.For)):
            if isinstance(n, c_ast.For) and n.init is not None and not isinstance(n.init, c_ast.DeclList):
                out += [p + ln for ln in self.lines_of_expr_stmt(n.init)]
            out.append(f'{p}loop {{')
            if not isinstance(n, c_ast.DoWhile) and n.cond is not None:
                out.append(f'{p}    if !{self.cond(n.cond)} {{ break; }}')
            self.emit_struct(n.stmt, ind + 1, out)
            if isinstance(n, c_ast.For) and n.next is not None:
                out += [p + '    ' + ln for ln in self.lines_of_expr_stmt(n.next)]
            if isinstance(n, c_ast.DoWhile):
                out.append(f'{p}    if !{self.cond(n.cond)} {{ break; }}')
            out.append(f'{p}}}')
            return
        if isinstance(n, c_ast.Return):
            out.append(p + (self.ret((I32, '0_i128')) if n.expr is None else self.ret(self.expr(n.expr))))
            return
        if isinstance(n, c_ast.Break):
            out.append(f'{p}break;')
            return
        out += [p + ln for ln in self.lines_of_expr_stmt(n)]

    def lower(self, n, ops, brk=None, cont=None):
        def L():
            self.tmp += 1
            return f'L{self.tmp}'
        if n is None or isinstance(n, c_ast.EmptyStatement):
            return
        if isinstance(n, c_ast.Compound):
            for it in n.block_items or []:
                self.lower(it, ops, brk, cont)
            return
        if isinstance(n, c_ast.Decl):
            if n.init is not None:
                ops.append(('code', self.assign_code(c_ast.ID(n.name), self.expr(n.init), False)[1]))
            return
        if isinstance(n, c_ast.Label):
            ops.append(('label', 'G_' + n.name))
            return self.lower(n.stmt, ops, brk, cont)
        if isinstance(n, c_ast.Goto):
            ops.append(('jmp', 'G_' + n.name))
            return
        if isinstance(n, c_ast.If):
            els, end = L(), L()
            ops.append(('jz', self.cond(n.cond), els))
            self.lower(n.iftrue, ops, brk, cont)
            ops.append(('jmp', end))
            ops.append(('label', els))
            self.lower(n.iffalse, ops, brk, cont)
            ops.append(('label', end))
            return
        if isinstance(n, (c_ast.While, c_ast.For)):
            if isinstance(n, c_ast.For) and n.init is not None and not isinstance(n.init, c_ast.DeclList):
                ops.append(('code', self.lines_of_expr_stmt(n.init)))
            top, nxt, end = L(), L(), L()
            ops.append(('label', top))
            if n.cond is not None:
                ops.append(('jz', self.cond(n.cond), end))
            self.lower(n.stmt, ops, end, nxt)
            ops.append(('label', nxt))
            if isinstance(n, c_ast.For) and n.next is not None:
                ops.append(('code', self.lines_of_expr_stmt(n.next)))
            ops.append(('jmp', top))
            ops.append(('label', end))
            return
        if isinstance(n, c_ast.DoWhile):
            top, nxt, end = L(), L(), L()
            ops.append(('label', top))
            self.lower(n.stmt, ops, end, nxt)
            ops.append(('label', nxt))
            ops.append(('jnz', self.cond(n.cond), top))
            ops.append(('label', end))
            return
        if isinstance(n, c_ast.Switch):
            v = self.t()
            st_, sc = self.expr(n.cond)
            ops.append(('code', [f'let {v} = {to_int(st_, sc)};']))
            end = L()
            cases, default = [], None
            for it in n.stmt.block_items or []:
                lab = L()
                if isinstance(it, c_ast.Case):
                    ct, cc = self.expr(it.expr)
                    cases.append((to_int(ct, cc), lab, it))
                elif isinstance(it, c_ast.Default):
                    default = lab
                    cases.append((None, lab, it))
            for ce, lab, _ in cases:
                if ce is not None:
                    ops.append(('jnz', f'({v} == ({ce}))', lab))
            ops.append(('jmp', default or end))
            for _, lab, it in cases:
                ops.append(('label', lab))
                for s in it.stmts or []:
                    self.lower(s, ops, end, cont)
            ops.append(('label', end))
            return
        if isinstance(n, c_ast.Return):
            ops.append(('ret', self.ret((I32, '0_i128')) if n.expr is None else self.ret(self.expr(n.expr))))
            return
        if isinstance(n, c_ast.Break):
            ops.append(('jmp', brk))
            return
        if isinstance(n, c_ast.Continue):
            ops.append(('jmp', cont))
            return
        ops.append(('code', self.lines_of_expr_stmt(n)))

    def emit_flat(self, out):
        ops = []
        self.lower(self.f.fd.body, ops)
        blocks, cur, names = [], [], {}
        for op in ops:
            if op[0] == 'label':
                blocks.append(cur)
                cur = []
                names[op[1]] = len(blocks)
            else:
                cur.append(op)
        blocks.append(cur)
        out.append('let mut pc: u32 = 0;')
        out.append('loop {')
        out.append('    match pc {')
        for i, b in enumerate(blocks):
            out.append(f'        {i} => {{')
            ended = False
            for op in b:
                if ended:
                    break
                if op[0] == 'code':
                    out += ['            ' + ln for ln in op[1]]
                elif op[0] == 'jmp':
                    out.append(f'            pc = {names[op[1]]}; continue;')
                    ended = True
                elif op[0] == 'jz':
                    out.append(f'            if !{op[1]} {{ pc = {names[op[2]]}; continue; }}')
                elif op[0] == 'jnz':
                    out.append(f'            if {op[1]} {{ pc = {names[op[2]]}; continue; }}')
                elif op[0] == 'ret':
                    out.append('            ' + op[1])
                    ended = True
            if not ended:
                if i + 1 < len(blocks):
                    out.append(f'            pc = {i + 1}; continue;')
                else:
                    out.append(f'            {self.ret((I32, "0_i128"))}')
            out.append('        }')
        out.append('        _ => unreachable!(),')
        out.append('    }')
        out.append('}')

    def generate_rust(self):
        f = self.f
        lines = []
        if self.flat:
            self.emit_flat(lines)
        else:
            self.emit_struct(self.f.fd.body, 0, lines)
            lines.append(self.ret((I32, '0_i128')))
        prologue = []
        for i, (name, t) in enumerate(f.params):
            a = f'arg(a, {i})'
            if name in self.slots:
                prologue.append(f'let mut v_{name}: f64 = {a} as f64;' if isf(t) else
                                f'let mut v_{name}: i128 = {W(t, a)};')
            else:
                o, tt = self.mems[name]
                prologue.append(st(tt, f'(fb - {lit(o)})', f'({a} as f64)' if isf(tt) else W(tt, a)))
        for name, t in self.slots.items():
            if name not in dict(f.params):
                prologue.append(f'let mut v_{name}: f64 = 0.0;' if isf(t) else f'let mut v_{name}: i128 = 0;')
        out = [f'pub fn f_{f.va:X}(r: &Rt, a: &[i128]) -> Res {{']
        placed = self.G.placed_strings(f)
        if placed:
            # generate.py: the string constants the reference engine places on this function's first call
            out.append(f'    r.place({lit(f.va)}, &[{", ".join(rbytes(x) for x in placed)}]);')
        out += ['    let fb = r.sp();',
               f'    r.set_sp(fb - {lit(self.frame_size)});',
               '    let ret: i128 = \'body: {']
        out += ['        ' + ln for ln in prologue + lines]
        out += ['    };', '    r.set_sp(fb);', '    Ok(ret)', '}']
        return out


class RustProgram(Program):
    def run(self, roots):
        for r in roots:
            self.want(r, root=True)
        out, failed = [], []
        while self.todo:
            va = self.todo.pop()
            f = self.parsed(va)
            if f is None:
                failed.append(va)
                out.append(f'pub fn f_{va:X}(_r: &Rt, _a: &[i128]) -> Res {{\n'
                           f'    Err(Error::Untranslated({va:#x}, "no usable pseudocode"))\n}}\n')
                continue
            try:
                g = RustGen(f, self)
                out.append('\n'.join(g.generate_rust()) + '\n')
            except Exception as e:
                failed.append(va)
                self.errors[va] = f'{type(e).__name__}: {e}'
                msg = f'{va:X}: not translated: {e}'.replace('\\', '\\\\').replace('"', '\\"')
                out.append(f'pub fn f_{va:X}(_r: &Rt, _a: &[i128]) -> Res {{\n'
                           f'    Err(Error::Untranslated({va:#x}, "{msg}"))\n}}\n')
        return out, failed


HEADER = '''// GENERATED by tools/assets/loaders/generate_rust.py (lizardpeter/modern-warfare-3-decomp) from
// analysis/{build}/pseudocode -- do not edit. The MW3 Store build's zone loaders as Rust, value for value the
// same as the Python reader (loaders_gen.py); tests/assets/loaders_gen_check.py checks both. A call returns Err (a
// read past the end of the zone, an untranslated function) and the error ends the load.
#![allow(non_snake_case, unused_imports, unused_mut, unused_variables, unused_assignments, unreachable_code, unused_parens,
         unused_braces, clippy::all)]
use super::rt::{arg, fdiv, fmod, s, sdiv, smod, wadd, wmul, wneg, wshl, wsub, Error, Res, Rt};

'''


def stand_in_tables():
    """stand_ins.py and the asset type names, as Rust: the build's addresses as one `BUILD` table (rt::Build), and
    the memory layout and type names every build shares (so the importer copies nothing by hand)."""
    import tomllib
    S = generate.S
    u = lambda v: f'{v:#x}'
    sys.path.insert(0, str(ROOT / 'tools' / 'assets'))
    from zone import ASSET_TYPES
    names = ', '.join(f'"{n}"' for n in ASSET_TYPES)
    shared = ['XASSETLIST_SIZE', 'BLOCKS', 'POOL', 'DVAR_AT', 'LINK_POOL', 'HEAP', 'HEAP_SIZE']
    consts = '\n'.join(f'    pub const {n}: u64 = {u(getattr(S, n))};' for n in shared)
    fields = ['READ', 'LINK_ASSET', 'FIND_ASSET', 'SL_GET_STRING', 'INIT_STREAMS', 'PUSH_STREAM', 'POP_STREAM',
              'LOAD_STREAM', 'CREATE_TEXTURE', 'ALLOC_STREAM_POS_8', 'LOAD_SCRIPT_STRING_LIST', 'LOAD_XASSET',
              'SIZE_HANDLERS', 'NAME_HANDLERS', 'G_ASSET_LIST', 'G_SCRIPT_STRING_LIST', 'G_VAR_XASSET', 'G_BLOCK_POS',
              'G_STREAM_POS', 'G_STREAM_BLOCK', 'ASSET_LIST']
    values = '\n'.join(f'    {n.lower()}: {u(getattr(S, n))},' for n in fields)
    skipped = ', '.join(u(a) for a in sorted(S.SKIPPED))
    dvars = ', '.join(f'({u(a)}, {int(v)})' for a, (_, v) in S.DVARS.items())
    no_ops = ', '.join(f'"{n}"' for n in S.NO_OPS)
    sys.path.insert(0, str(ROOT / 'tools' / 'assets'))
    import image
    wavelet = ', '.join(u(stand_ins.pair(S.BUILD, image.WAVELET_TABLES[k])) for k in ('last', 'first', 'chroma'))
    cfg = next(b for b in tomllib.loads((ROOT / 'target.toml').read_text())['build'] if b['id'] == S.BUILD)
    sha = cfg['exe']['sha256']
    assert len(bytes.fromhex(sha)) == 32
    return f'''
/// This build's stand-ins (stand_ins.for_build("{S.BUILD}")): what the loaders call that is not stream loading.
pub static BUILD: crate::rt::Build = crate::rt::Build {{
    id: "{S.BUILD}",
    exe_sha256: "{sha}",
    funcs: FUNCS,
{values}
    skipped: &[{skipped}],
    dvars: &[{dvars}],
    wavelet_tables: [{wavelet}],
}};

/// stand_ins.py: where load.py puts things (the same in every build), and the names it gives.
pub mod stand_ins {{
{consts}
    /// imports called by name that do nothing for a single reader (lock brackets, waits)
    pub const NO_OPS: &[&str] = &[{no_ops}];
    /// tools/assets/zone.py ASSET_TYPES: the type names, by number
    pub const ASSET_TYPES: &[&str] = &[{names}];
}}
'''


def main():
    use_build(sys.argv[1] if len(sys.argv) > 1 else 'iw5mp_ship')
    p = RustProgram()
    out, failed = p.run(generate.ROOTS)
    table = ',\n'.join(f'    ({va:#x}, f_{va:X} as Func)' for va in sorted(p.done))
    text = (HEADER.replace('{build}', generate.BUILD) + '\n'.join(out) + '\npub type Func = fn(&Rt, &[i128]) -> Res;\n\n'
            '/// Every translated function by address, sorted (for indirect calls).\n'
            f'pub static FUNCS: &[(u64, Func)] = &[\n{table},\n];\n')
    text += stand_in_tables()
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(text)
    print(f'{len(out)} functions, {len(failed)} not translated, {len(text) // 1024} KiB -> {OUT}')
    import collections
    kinds = collections.Counter(re.sub(r' in [0-9A-F]{8,9}', '', e) for e in p.errors.values())
    for k, n in kinds.most_common():
        print(f'  {n:4d}  {k}')


if __name__ == '__main__':
    main()
