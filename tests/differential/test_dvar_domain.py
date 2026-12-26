"""Domain, registration and text conversion in the Store dvar implementation."""
import struct
import zlib

import test_dvar_registry as registry
import test_dvar_variant as variant
from harness import X, _crt_args, _crt_cstr
from test_dvar_variant import DVAR, FIRST, SECOND, THIRD, NEW, PREDICATE, case, noop, pointer, scalar, state


def latched(count, change, busy):
    def init(w):
        registry.registry(count, writers=busy)(w)
        for i in range(count):
            addr = registry.POOL + 96 * i
            w.write(addr + 16, bytes(16))
            w.write(addr + 32, variant.vector(0., 0., 0., float(i == change)))
    return {"args": [], "setup": init}


def register(t, value, n, flags):
    name = b"Mixed_Case"
    bucket = sum((119 + i) * b for i, b in enumerate(name.lower())) & 1023

    def init(w):
        state(t)(w)
        registry.registry(ready=True, readers=n == 4095, writers=n == 1)(w)
        w.u32(registry.COUNT, n)
        w.ptr(registry.HASH + bucket * 8, DVAR)
        w.write(registry.POOL + n * 96, b"\xcd" * 96)
        w.ptr(registry.SORTED + 8 * n, 0)
    return {"args": [name + b"\0", t, flags, value, bytes(range(16)), b"description\0"], "setup": init}


def copy_string(mu):
    return NEW if _crt_args(mu, 1)[0] == FIRST else SECOND


def formatted(start):
    # Only compare the active arguments. Win64 variadic floats are promoted to
    # doubles, then also passed in integer registers for the first four slots.
    def capture(mu, raw):
        fmt = _crt_cstr(mu, raw)
        args = _crt_args(mu, 4)[start:]
        sp = mu.reg_read(X.UC_X86_REG_RSP)
        while len(args) < fmt.count(b"%"):
            offset = 40 + 8 * (start + len(args) - 4)
            args.append(struct.unpack("<Q", mu.mem_read(sp + offset, 8))[0])
        if fmt == b"%s":
            return fmt, _crt_cstr(mu, args[0])
        if fmt == b"%i":
            return fmt, args[0] & 0xffffffff
        return fmt, tuple(args[:fmt.count(b"%")])
    return capture


def print_buffer(mu):
    mu.mem_write(_crt_args(mu, 1)[0], b"X\0")
    return 1


def strings(buffer):
    for kind, value in variant.TYPED + [(7, pointer(FIRST)), (0, scalar(0)), (0, scalar(0xff)),
                                         (10, scalar(0)), (8, scalar(0x0af3b702)), (1, variant.vector(-0.))]:
        for count in ((0, 3) if kind == 6 else (0,)):
            def init(w, t=kind, n=count):
                state(t)(w)
                if t == 6:
                    w.u32(DVAR + 64, n)
                    w.ptr(DVAR + 72, w.alloc(struct.pack("<QQQ", FIRST, SECOND, THIRD)))
            for size in ((2, 16) if buffer else (0,)):
                yield {"args": [DVAR, value] + ([b"\xaa" * 16, size] if buffer else []), "setup": init}


def codinfo(index):
    def init(w):
        w.u32(0x14056B170 + 4 * index, zlib.crc32(b"fixture"))
    return {"args": [b"FiXTURE\0"], "setup": init}


TYPES = variant.TYPED + [(7, pointer(FIRST))]
CASES = [
    case("AddFlags", [{"args": [DVAR, mask], "setup": state(5, old)}
                      for mask in (0, 0x100, 0x80000000, 0xffffffff) for old in (0, 0x14, 0xffffffff)]),
    registry.case("AnyLatchedValues", [latched(n, i, busy) for n in (0, 1, 5)
                  for i in (-1, 0, 2, 4) for busy in (0, 1)], ret="bool"),
    variant.effects("ChangeResetValue", variant.WRITES),
    case("ClampValueToDomain", [[b"\xcc" * 24, t, v, scalar(2), d] for t, v, d in variant.domain_inputs()], "uint64"),
    registry.case("RegisterNew", [register(t, v, n, f) for t, v in TYPES
                  for n in (0, 1, 4095) for f in (0, 0x100, 0xffffffff)], ret="uint64",
                  fakes={"Sys_TempPriorityAtLeastNormalBegin": registry.begin_priority,
                         "Sys_TempPriorityAtLeastNormalEnd": noop, "CopyString": copy_string},
                  observe={"Sys_TempPriorityAtLeastNormalBegin": "", "Sys_TempPriorityAtLeastNormalEnd": "v",
                           "CopyString": "s"}),
    case("ValueToString", list(strings(False)), "cstr", fakes={"va": lambda mu: NEW}, observe={"va": (formatted(1),)}),
    case("ValueToStringBuffer", list(strings(True)), fakes={"Com_sprintf": print_buffer},
         observe={"Com_sprintf": ("q", "i", formatted(3))}),
    {"name": "sub_140313FA0", "builds": ["iw5mp_ship"], "inputs": [[0], [1]], "ret": "void"},
    {"name": "sub_1403156B0", "builds": ["iw5mp_ship"], "ret": "void",
     "inputs": [{"args": [DVAR, callback], "setup": state(5, predicate=accept, current=scalar(9))}
                for accept in (False, True) for callback in (0, PREDICATE)],
     "fakes": {PREDICATE: lambda mu: mu.mem_read(variant.ON_MAIN + 1, 1)[0], "Dvar_SetVariant": noop},
     "observe": {PREDICATE: "qv", "Dvar_SetVariant": "qvi"}},
    {"name": "sub_140313730", "builds": ["iw5mp_ship"], "ret": "bool",
     "inputs": [[s + b"\0"] for s in (b"", b"unknown", b"AB_CD", b"X" * 64, b"x" * 128)]
               + [codinfo(i) for i in (0, 14, 28)]},
]
