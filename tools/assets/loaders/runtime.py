"""What the generated loaders (analysis/iw5mp_ship/assets/loaders_gen.py, written by generate.py) run on: memory
access, the C stack pointer, string constants and indirect calls. The same stack and string-constant addresses as
compiler.Machine, so both engines leave the same memory behind (tests/assets/loaders_gen_check.py). Ported from
lizardpeter/black-ops-2-decomp."""
import struct

from c_model import Mem


class Untranslated(RuntimeError):
    pass


class Runtime:
    STACK = 0x7FFE00000000

    def __init__(self, mem: Mem, funcs, hooks):
        self.mem, self.funcs, self.hooks = mem, funcs, hooks
        self.sp = self.STACK
        self.strings = {}
        self.placed = set()
        m = mem
        page_mask, pages, size = mem.PAGE - 1, mem.pages, mem.PAGE

        def ld(a, n, signed):
            o = a & page_mask
            if o + n <= size:
                pg = pages.get(a - o)
                if pg is None:
                    pg = m._page(a)
                return int.from_bytes(pg[o:o + n], 'little', signed=signed)
            return int.from_bytes(m.read(a, n), 'little', signed=signed)

        def st(a, n, v):
            b = (v & ((1 << (8 * n)) - 1)).to_bytes(n, 'little')
            o = a & page_mask
            if o + n <= size:
                pg = pages.get(a - o)
                if pg is None:
                    pg = m._page(a)
                pg[o:o + n] = b
            else:
                m.write(a, b)
        # loads read the pages directly; a Mem subclass that watches writes (load.WatchedMem) sees every store
        self.ld = ld
        if type(mem).write is Mem.write:
            self.st = st
        else:
            self.st = lambda a, n, v: m.write(a, (v & ((1 << (8 * n)) - 1)).to_bytes(n, 'little'))

    def ldf(self, a, n):
        return struct.unpack('<f' if n == 4 else '<d', self.mem.read(a, n))[0]

    def stf(self, a, n, v):
        self.mem.write(a, struct.pack('<f' if n == 4 else '<d', v))

    def memset(self, d, v, n):
        self.mem.write(d, bytes([v & 0xFF]) * n)
        return d

    def memcpy(self, d, s, n):
        self.mem.write(d, self.mem.read(s, n))
        return d

    def cstring(self, s):
        a = self.strings.get(s)
        if a is None:
            a = self.strings[s] = 0x7FF100000000 + sum(len(k) for k in self.strings)
            self.mem.write(a, s)
        return a

    def place(self, va, strings):
        """Place a function's string constants on its first call, as compiler.py does when it compiles it."""
        self.placed.add(va)
        for b in strings:
            self.cstring(b)

    def call(self, target, args):
        h = self.hooks.get(target)
        if h is not None:
            return h(self, args)
        f = self.funcs.get(target)
        if f is None:
            self.untranslated(target)
        return f(*args)

    @staticmethod
    def untranslated(va):
        raise Untranslated(f'{va:X} is outside the translated loaders and has no stand-in (stand_ins.py)')
