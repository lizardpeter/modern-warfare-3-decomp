"""Run a library function of the original exe and its open-source counterpart from the same machine state.

The exe and a DLL of external/'s source (build.py) are mapped into one Unicorn machine. A test calls the exe's own
functions, as the game would. Every time one that records/library.tsv names is entered, whoever called it, the run stops there:
the exe's function runs to its return and everything it wrote is undone; the library's function runs from the same registers
and memory, and is undone; the two are compared; then the exe carries on. So a function deep inside the library is tested on the
states it really sees, and needs no test of its own.

Two runs agree when they return the same value, as wide as the prototype says, and leave the same memory, bit for bit: a float
one unit off in its last place is a difference. `off` keeps, per function, the largest relative difference between floats that
both sides left, to say how far apart two that differ are. Not compared:

- the stack below the entry, and the caller's space for the arguments, which are the callee's to use;
- blocks allocated and freed again during the call;
- bytes that depend on what the stack or a malloc block held before (the exe's function is run again over other
  fillings to find them): padding, and fields nobody sets.

A pointer to a function or constant of the DLL equals one to the exe's copy of it. `shared` lists the globals both
have: the DLL's copies are set from the exe's before each run and compared as if they were the exe's.

A function is replayed on its first entries (three, or `first`), then on every entry whose number is a power of two.
"""
import math
import struct
from collections import defaultdict

import pefile
from unicorn import UC_ARCH_X86, UC_HOOK_CODE, UC_HOOK_MEM_WRITE, UC_MODE_64, Uc, UcError
from unicorn import x86_const as X

M32, M64 = (1 << 32) - 1, (1 << 64) - 1
ARGS = (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9)
RSP, RIP, RAX, XMM0 = X.UC_X86_REG_RSP, X.UC_X86_REG_RIP, X.UC_X86_REG_RAX, X.UC_X86_REG_XMM0
STACK, STACK_SIZE = 0x10000000, 0x400000
STACK_USED = 0x200000   # how far below its entry a function may write
HEAP, HEAP_SIZE = 0x20000000, 0x8000000
STUBS, SORT, STUBS_SIZE = 0x30000000, 0x30008000, 0x10000
RETURN, TEB = 0x31000000, 0x32000000
FILLS = (0xA7, 0x5C)
LIMIT = 180   # seconds, for what never returns: a modular exponentiation takes 20 on a busy machine
# return types narrower or wider than an int
WIDTHS = {"unsigned char": 1, "uint8": 1, "char": 1, "Byte": 1, "ulong64": 8, "mp_word": 8}
POINTERS = {"voidpf", "voidp"}
FLOATS = {"float", "dReal"}
XMMS = (X.UC_X86_REG_XMM0, X.UC_X86_REG_XMM1, X.UC_X86_REG_XMM2, X.UC_X86_REG_XMM3)
# the C runtime's math functions, rounded to the type they return. Both sides call the same ones, so what is compared is what
# they are called with and what is done with the result, not Microsoft's last bit
MATH = {"sqrtf": math.sqrt, "sinf": math.sin, "cosf": math.cos, "asinf": math.asin, "atan2f": math.atan2, "floor": math.floor,
        "copysignf": math.copysign}


def f32(v):
    """v rounded to a float; NaN and infinity stay what they are."""
    try:
        return struct.unpack("<f", struct.pack("<f", v))[0]
    except OverflowError:
        return math.copysign(math.inf, v)


class Fault(RuntimeError):
    """A call that read, wrote or jumped where there is nothing."""


class Replay:
    def __init__(self, exe, library, functions, shared=(), sort=b"\xc3"):
        """library: build.build()'s result. functions: {address in the exe: (source file name, function)}.
        shared: [(address in the DLL, size, address in the exe)]."""
        dll, addresses, prototypes, _ = library
        mu = self.mu = Uc(UC_ARCH_X86, UC_MODE_64)
        self.images, self.imports = [], {}
        for path in (exe, dll):
            pe = pefile.PE(str(path))
            base, image = pe.OPTIONAL_HEADER.ImageBase, pe.get_memory_mapped_image()
            size = (pe.OPTIONAL_HEADER.SizeOfImage + 0xFFF) & ~0xFFF
            mu.mem_map(base, size)
            mu.mem_write(base, bytes(image[:size]))
            self.images.append((base, base + size))
            for d in getattr(pe, "DIRECTORY_ENTRY_IMPORT", []):
                for i in d.imports:
                    stub = STUBS + 16 * len(self.imports)
                    self.imports[stub] = i.name.decode() if i.name else f"#{i.ordinal}"
                    mu.mem_write(i.address, struct.pack("<Q", stub))
        for va, size in ((STUBS, STUBS_SIZE), (STACK, STACK_SIZE), (HEAP, HEAP_SIZE), (RETURN, 0x1000), (TEB, 0x10000)):
            mu.mem_map(va, size)
        mu.mem_write(STUBS, b"\xc3" * STUBS_SIZE)
        mu.mem_write(SORT, sort)
        mu.msr_write(0xC0000101, TEB)
        for at, v in ((0x08, STACK + STACK_SIZE), (0x10, STACK), (0x30, TEB), (0x58, TEB + 0x3000), (0x3000, TEB + 0x4000)):
            mu.mem_write(TEB + at, struct.pack("<Q", v))

        self.names, self.shared = functions, list(shared)
        self.twin, self.back, self.kind, self.arguments, self.missing = {}, {}, {}, {}, []
        for va, key in functions.items():
            if key not in addresses:
                self.missing.append(key)
                continue
            self.twin[va], self.back[addresses[key]] = addresses[key], va
            self.kind[va], self.arguments[va] = prototypes[key]
        self.brk, self.log, self.freed, self.fill, self.replaying = HEAP, None, [], 0, False
        self.hit = self.skip = None
        self.entries, self.results = defaultdict(int), defaultdict(lambda: [0, []])  # results: [replays, [differences]]
        self.first = 3
        self.before = {}   # {exe function: fn(machine)} run before the library's function only (a changed signature)
        self.moved = {}    # {exe function: fn(machine) -> {address the library writes: where the game's layout has it}}
        self.off = {}      # {exe function: largest relative difference of a float}, or None if something else differed
        self.padding = {}  # {exe function: fn(machine) -> addresses not to compare}
        self.changed = {}  # {exe function: fn(machine) -> True where only the game's change to it applies: not replayed}
        self.files = {}    # {path: bytes}: what fopen finds
        self.unmodelled = set()
        mu.hook_add(UC_HOOK_CODE, self._on_import, begin=STUBS, end=SORT - 1)
        for va in self.twin:
            mu.hook_add(UC_HOOK_CODE, self._on_entry, begin=va, end=va)

    # -- memory
    def alloc(self, size, data=b"", fill=0):
        p = self.brk + 16
        self.mu.mem_write(self.brk, struct.pack("<QQ", size, 0))
        self.brk = (p + size + 31) & ~15
        if self.brk > HEAP + HEAP_SIZE:
            raise MemoryError
        self.write(p, bytes(data) or bytes([fill]) * size)
        return p

    def string(self, data):
        return self.alloc(len(data) + 1, bytes(data) + b"\0")

    def write(self, va, data):
        if data:
            if self.log is not None:
                self.log.append((va, bytes(self.mu.mem_read(va, len(data)))))
            self.mu.mem_write(va, bytes(data))

    def u32(self, va, v):
        self.write(va, struct.pack("<I", v & M32))

    def u64(self, va, v):
        self.write(va, struct.pack("<Q", v & M64))

    def read(self, va, n):
        return bytes(self.mu.mem_read(va, n))

    def r32(self, va):
        return struct.unpack("<I", self.read(va, 4))[0]

    def r64(self, va):
        return struct.unpack("<Q", self.read(va, 8))[0]

    def cstr(self, va):
        out = b""
        while b"\0" not in out:
            out += self.read(va + len(out), 16)
        return out.split(b"\0")[0]

    # -- the C runtime
    def _on_import(self, mu, address, size, user):
        name = self.imports.get(address)
        if name == "qsort":
            mu.reg_write(RIP, SORT)
            return
        v = self._model(name)
        sp = mu.reg_read(RSP)
        mu.reg_write(RSP, sp + 8)
        if v is not None:
            mu.reg_write(RAX, v & M64)
        mu.reg_write(RIP, self.r64(sp))

    def _free(self, p):
        if p and self.log is not None:
            self.freed.append((p, self.r64(p - 16)))

    def f32(self, va):
        return struct.unpack("<f", self.read(va, 4))[0]

    def floats(self, va, values):
        self.write(va, struct.pack(f"<{len(values)}f", *values))

    def _math(self, name):
        double = name == "floor"
        size, code = (8, "<d") if double else (4, "<f")
        a = [struct.unpack(code, (self.mu.reg_read(r) & (1 << 8 * size) - 1).to_bytes(size, "little"))[0] for r in XMMS[:2]]
        try:
            v = MATH[name](*a[:2 if name in ("atan2f", "copysignf") else 1])
        except (ValueError, OverflowError):  # out of the function's domain, or not a number
            v = math.nan
        self.mu.reg_write(XMM0, int.from_bytes(struct.pack(code, float(v) if double else f32(v)), "little"))

    def _model(self, name):
        if name in MATH:
            return self._math(name)
        a = [self.mu.reg_read(r) for r in ARGS]
        if name == "malloc":
            return self.alloc(a[0], fill=self.fill)
        if name == "calloc":
            return self.alloc(a[0] * a[1])
        if name == "free":
            return self._free(a[0])
        if name == "realloc":
            p = self.alloc(a[1], fill=self.fill)
            if a[0]:
                self.write(p, self.read(a[0], min(a[1], self.r64(a[0] - 16))))
                self._free(a[0])
            return p
        if name in ("memcpy", "memmove"):
            self.write(a[0], self.read(a[1], a[2]) if a[2] else b"")
            return a[0]
        if name == "memset":
            self.write(a[0], bytes([a[1] & 0xFF]) * a[2])
            return a[0]
        if name in ("memcmp", "strcmp"):
            x, y = (self.read(p, a[2]) if name == "memcmp" else self.cstr(p) for p in a[:2])
            return (x > y) - (x < y)
        if name == "strlen":
            return len(self.cstr(a[0]))
        if name == "toupper":
            c = a[0] & M32
            return c - 32 if 97 <= c <= 122 else c
        if name == "abs":
            v = a[0] & M32
            return v if v < 1 << 31 else (1 << 32) - v
        if name in self.FILE_FUNCTIONS:
            return self._file(name, *a)
        self.unmodelled.add(name)
        return 0

    # A FILE is 16 bytes of the machine's memory: which of `files`, and the position, so that undoing a run undoes it too
    FILE_FUNCTIONS = {"fopen", "fclose", "fread", "fseek", "_fseeki64", "ftell", "_ftelli64", "ferror"}

    def _file(self, name, a, b, c, d):
        signed = lambda v, bits: (v & (1 << bits) - 1) - ((v >> bits - 1 & 1) << bits)  # noqa: E731
        paths = list(self.files)
        if name == "fopen":
            path = self.cstr(a)
            assert self.cstr(b) == b"rb"
            return self.alloc(16, struct.pack("<QQ", paths.index(path) + 1, 0)) if path in self.files else 0
        f = d if name == "fread" else a
        which, at = struct.unpack("<QQ", self.read(f, 16))
        if not 1 <= which <= len(paths):
            raise MemoryError(f"{name} on something that is not an open file")
        data = self.files[paths[which - 1]]
        if name == "fclose":
            self.write(f, bytes(8))
            self._free(f)
            return 0
        if name == "fread":
            got = data[at:at + b * c]
            self.write(a, got)
            self.u64(f + 8, at + len(got))
            return len(got) // b if b else 0
        if name in ("fseek", "_fseeki64"):
            to = (0, at, len(data))[c & M32] + signed(b, 32 if name == "fseek" else 64)
            if to < 0:
                return M64
            self.u64(f + 8, to)
            return 0
        return at if "tell" in name else 0

    # -- running
    def call(self, va, *args, seconds=LIMIT):
        """Call an exe function; returns RAX, or XMM0's low float where the prototype says so. A Python float is passed as one."""
        mu, sp = self.mu, STACK + STACK_SIZE - 0x10008
        mu.mem_write(sp, struct.pack("<Q", RETURN))
        for i, v in enumerate(args):
            if isinstance(v, float):
                v = struct.unpack("<I", struct.pack("<f", v))[0]
                if i < 4:
                    mu.reg_write(XMMS[i], v)
                    continue
            if i < 4:
                mu.reg_write(ARGS[i], v & M64)
            else:
                mu.mem_write(sp + 8 + 8 * i, struct.pack("<Q", v & M64))
        mu.reg_write(RSP, sp)
        self.skip, pc = None, va
        while True:
            self.hit = None
            try:
                mu.emu_start(pc, RETURN, timeout=seconds * 1_000_000)
            except UcError as e:
                raise Fault(f"{va:X} {self.names.get(va)}: {e} at {mu.reg_read(RIP):X}") from e
            if self.hit is None:
                if mu.reg_read(RIP) != RETURN:
                    raise RuntimeError(f"{va:X} {self.names.get(va)} did not return in {seconds} s")
                return mu.reg_read(RAX)
            pc = self.skip = self.hit
            self._replay(pc)

    def _on_entry(self, mu, address, size, user):
        if self.replaying:
            return
        if self.skip == address:
            self.skip = None
            return
        if address in self.changed and self.changed[address](self):
            return
        self.entries[address] += 1
        n = self.entries[address]
        if n <= self.first or n & (n - 1) == 0:
            self.hit = address
            mu.emu_stop()

    def _run(self, pc, arguments, before=None, fill=0):
        """Run one function from the current state, then undo it. (error, value returned, {address: byte it left})"""
        mu, sp = self.mu, self.mu.reg_read(RSP)
        self.log, self.freed, self.fill, self.replaying, brk = [], [], fill, True, self.brk
        prepared = 0
        context, back = mu.context_save(), self.read(sp, 8)
        hook = mu.hook_add(UC_HOOK_MEM_WRITE, lambda mu, t, a, n, v, u: self.log.append((a, bytes(mu.mem_read(a, n)))))
        error = None
        try:
            if before:
                before(self)
            prepared = len(self.log)   # what `before` wrote is undone, but is no result of the function
            mu.mem_write(sp, struct.pack("<Q", RETURN))
            mu.emu_start(pc, RETURN, timeout=LIMIT * 1_000_000)
            if mu.reg_read(RIP) != RETURN:
                error = "did not return"
        except (UcError, MemoryError) as e:
            error = f"{e} at {mu.reg_read(RIP):X}"
        kind = self.kind.get(pc) or self.kind.get(self.back.get(pc))
        result = mu.reg_read(XMM0) & M32 if kind in FLOATS else mu.reg_read(RAX)
        gone = {a for p, n in self.freed for a in range(p, p + n)}
        own = range(sp - STACK_USED, sp + 8 + 8 * max(4, arguments))
        written = {a + i for a, old in self.log[prepared:] for i in range(len(old))}
        left = {a: mu.mem_read(a, 1)[0] for a in written if a not in own and a not in gone}
        for a, old in reversed(self.log):
            mu.mem_write(a, old)
        mu.mem_write(sp, back)
        mu.hook_del(hook)
        mu.context_restore(context)
        self.log, self.fill, self.replaying, self.brk = None, 0, False, brk
        return error, result, left

    def _imported(self, code):
        """The name of the import the code at an address jumps to (what both images' vtables have for a pure function)."""
        if not any(lo <= code < hi for lo, hi in self.images):
            return None
        jump = self.read(code, 6)
        return self.imports.get(self.r64(code + 6 + struct.unpack("<i", jump[2:])[0])) if jump[:2] == b"\xFF\x25" else None

    def _same(self, x, y):
        """A value the exe's function left and one the library's did, both as pointers."""
        if x == y or self.back.get(y) == x:
            return True
        exe, dll = self.images
        if not (exe[0] <= x < exe[1] and dll[0] <= y < dll[1]):
            return False
        p, q = struct.unpack("<QQ", self.read(x, 16)), struct.unpack("<QQ", self.read(y, 16))
        return all(u == v or self.back.get(v) == u or self._imported(u) and self._imported(u) == self._imported(v)
                   or exe[0] <= u < exe[1] and dll[0] <= v < dll[1] and self.read(u, 8) == self.read(v, 8) for u, v in zip(p, q))

    def _apart(self, va, differ, mine, theirs, returned):
        """Note how far apart two results are, if all that differs is floats."""
        pairs = [(mine(a), theirs(a)) for a in {a & ~3 for a in differ}]
        if returned is None or self.off.get(va, 0) is None:
            self.off[va] = None
            return
        pairs.append(tuple(struct.pack("<I", v & M32) for v in returned))
        for x, y in pairs:
            x, y = struct.unpack("<f", x)[0], struct.unpack("<f", y)[0]
            if x == y or x != x and y != y:
                continue
            if not (math.isfinite(x) and math.isfinite(y)) or 0 < min(abs(x), abs(y)) < 1e-30:
                self.off[va] = None
                return
            self.off[va] = max(self.off.get(va, 0), abs(x - y) / max(abs(x), abs(y), 1e-3))

    def _replay(self, va):
        for at, n, exe in self.shared:
            self.mu.mem_write(at, self.read(exe, n))
        count = self.arguments[va]
        error, value, left = self._run(va, count)
        if error:
            return  # the original fails here itself
        result = self.results[va]
        result[0] += 1
        error2, value2, left2 = self._run(self.twin[va], count, self.before.get(va))
        if error2:
            result[1].append(f"the library's {error2}")
            return
        dll = self.images[1]
        moved, place = {}, self.moved[va](self) if va in self.moved else {}
        for a, b in left2.items():
            a = place.get(a, a)
            if dll[0] <= a < dll[1]:  # the library's own globals: compared only if shared
                a = next((exe + a - at for at, n, exe in self.shared if at <= a < at + n), None)
            if a is not None:
                moved[a] = b
        now = lambda w, a: w[a] if a in w else self.mu.mem_read(a, 1)[0]  # noqa: E731
        word = lambda w, a: struct.unpack("<Q", bytes(now(w, (a & ~7) + i) for i in range(8)))[0]  # noqa: E731
        word4 = lambda w, a: bytes(now(w, a + i) for i in range(4))  # noqa: E731
        differ = {a for a in left.keys() | moved.keys() if now(left, a) != now(moved, a)
                  and not self._same(word(left, a), word(moved, a))}
        if va in self.padding:
            differ -= set(self.padding[va](self))
        for fill in FILLS:  # two, as what was there before can be the first
            if not differ:
                break
            sp = self.mu.reg_read(RSP)
            old = self.read(sp - 0x20000, 0x20000)
            self.mu.mem_write(sp - 0x20000, bytes([fill]) * 0x20000)
            again = self._run(va, count, fill=fill)[2]
            self.mu.mem_write(sp - 0x20000, old)
            differ = {a for a in differ if now(left, a) == now(again, a)}
        said = ""
        kind = self.kind[va]
        if "*" in kind or kind in POINTERS:
            if not self._same(value, value2):
                said = f"returned {value:X}, the library {value2:X}"
        elif kind != "void":
            mask = (1 << 8 * WIDTHS.get(kind, 4)) - 1
            if value & mask != value2 & mask:
                said = f"returned {value & mask:X}, the library {value2 & mask:X}"
        if said or differ:
            self._apart(va, differ, lambda a: word4(left, a), lambda a: word4(moved, a),
                        (value, value2) if kind in FLOATS else (0, 0) if not said else None)
        if differ:
            a = min(differ)
            said += f" {len(differ)} bytes differ, first at {a:X}: {now(left, a):02X}, the library {now(moved, a):02X}"
        if said:
            result[1].append(said.strip())
