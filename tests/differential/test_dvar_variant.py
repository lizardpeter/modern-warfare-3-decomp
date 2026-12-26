"""Dvar_SetVariant and its helpers against the x64 Store code.

Exercise the actual type dispatch and latch/reset paths. Keep the string allocator,
main-thread rendezvous and optional application predicate at observed boundaries.
"""
import struct

from harness import OBJECTS, TLS_BLOCK, _crt_args

DVAR = OBJECTS + 0x4000
FIRST, SECOND, THIRD, OTHER, NEW = [DVAR + i * 0x100 for i in range(1, 6)]
FLAGS, ON_MAIN = NEW + 32, NEW + 64
AUTOEXEC = 0x1489C0332
PREDICATE = 0x1403130D0  # hooked and used only as a callback
TLS_FLAGS = TLS_BLOCK + 0x28
ALL = 0xffffffff
ZERO = bytes(16)


def scalar(n):
    return struct.pack("<I", n & ALL) + b"\xa1" * 12


def vector(*v):
    return struct.pack("<" + "f" * len(v), *v).ljust(16, b"\x9b")


def pointer(p):
    return struct.pack("<Q", p) + b"\xe3" * 8


def pair(a, b):
    return struct.pack("<ii", a, b) + b"\xbc" * 8


def state(kind, flags=0, *, allowed=ALL, main=True, predicate=None, strings=(FIRST, SECOND, THIRD), current=ZERO,
          autoexec=False, name=b"test", external_flag=0):
    def init(w):
        w.ptr(DVAR, w.cstr(name))
        w.u32(DVAR + 8, flags)
        w.u8(DVAR + 12, kind)
        w.write(DVAR + 16, current)
        w.write(DVAR + 32, b"\x13" * 16)
        w.write(DVAR + 48, scalar(1))
        if kind == 7:
            for i, p in enumerate(strings, 1):
                w.ptr(DVAR + 16 * i, p)
        for p, s in [(FIRST, b"one"), (SECOND, b"two"), (THIRD, b"three"), (OTHER, b"four"), (NEW, b"copy")]:
            w.write(p, s + b"\0")
        w.write(DVAR + 64, pair(-10, 10) if kind == 5 else pair(3, 0) if kind == 6 else vector(-1., 1.))
        w.ptr(DVAR + 80, PREDICATE if predicate is not None else 0)
        w.u8(ON_MAIN, main)
        w.u8(ON_MAIN + 1, bool(predicate))
        w.u32(FLAGS, 0x41000)
        w.ptr(0x148956320, FLAGS)
        w.u8(0x14056B160, external_flag)
        w.u8(AUTOEXEC, autoexec)
        w.u32(TLS_FLAGS, 0x80000000)
        w.u32(TLS_FLAGS + 4, allowed)
    return init


def noop(mu):
    return 0


def case(name, inputs, ret="void", **kwargs):
    return {"name": "Dvar_" + name, "ret": ret, "inputs": inputs, "builds": ["iw5mp_ship"], **kwargs}


def effects(name, inputs, command=False):
    fakes = {"CopyString": lambda mu: NEW, "FreeString": noop, "Com_LogFileOpen": lambda mu: 1,
             "Sys_IsMainThread": lambda mu: mu.mem_read(ON_MAIN, 1)[0], "SV_WaitServer": noop,
             "Com_CheckError": noop, PREDICATE: lambda mu: mu.mem_read(ON_MAIN + 1, 1)[0]}
    observe = {"CopyString": "s", "FreeString": "q", "Com_LogFileOpen": "", "Sys_IsMainThread": "",
               "SV_WaitServer": "", "Com_CheckError": "", PREDICATE: "qv"}
    if command:
        fakes.update(Dvar_FindMalleableVar=lambda mu: DVAR if _crt_args(mu, 1)[0] and mu.mem_read(_crt_args(mu, 1)[0], 1)[0] == 116 else 0,
                     Dvar_RegisterString=lambda mu: DVAR if mu.mem_read(_crt_args(mu, 1)[0], 1)[0] == 110 else 0,
                     Dvar_SetFromStringFromSource=noop)
        observe.update(Dvar_FindMalleableVar="s", Dvar_RegisterString="ssis", Dvar_SetFromStringFromSource="qsi")
    return case(name, inputs, fakes=fakes, observe=observe)


def domain_inputs():
    out = [[t, scalar(n), pair(lo, hi)] for t in (0, 5, 6, 7, 8, 10, 255)
           for n in (-2**31, -1, 0, 1, 2, 3, 2**31 - 1) for lo, hi in ((-2, 2), (0, 0), (3, 4))]
    for t in (1, 2, 3, 4, 9):
        for i in range(4):
            for x in (-float("inf"), -1., -0.5, -0., 1., 1.000001, float("inf"), float("nan")):
                v = [0.] * 4
                v[i] = x
                out.append([t, vector(*v), vector(-1., 1.)])
    return out


def equal_inputs():
    out = [[t, scalar(a), scalar(b)] for t in (0, 5, 6, 8, 10, 255)
           for a, b in ((1, 1), (1, 257), (2, 1), (-1, 0), (0, 0x80000000))]
    for t in (1, 2, 3, 4, 9):
        for i in range(4):
            for x, y in ((0., -0.), (0., 1.), (float("nan"), float("nan")), (float("inf"), float("inf"))):
                a, b = [0.] * 4, [0.] * 4
                a[i], b[i] = x, y
                out.append([t, vector(*a), vector(*b)])
    for a, b in ((b"a", b"a"), (b"a", b"A"), (b"", b""), (b"abc", b"abcd")):
        def init(w, x=a, y=b):
            w.write(FIRST, x + b"\0")
            w.write(SECOND, y + b"\0")
        out.append({"args": [7, pointer(FIRST), pointer(SECOND)], "setup": init})
    return out


STRINGS = [(FIRST, SECOND, THIRD), (FIRST, FIRST, THIRD), (FIRST, SECOND, FIRST),
           (FIRST, SECOND, SECOND), (FIRST, FIRST, FIRST), (FIRST, 0, 0), (0, 0, 0)]
TYPED = [(0, scalar(1)), (1, vector(.5)), (2, vector(.25, .5)), (3, vector(.5, .25, .125)),
         (4, vector(.5, .25, .125, 1.)), (5, scalar(-2)), (6, scalar(2)), (8, scalar(0x404080ff)),
         (9, vector(1., .5, 0.))]
WRITES = [{"args": [DVAR, v], "setup": state(t)} for t, v in TYPED]
WRITES += [{"args": [DVAR, pointer(p)], "setup": state(7, strings=aliases)}
           for aliases in STRINGS for p in (FIRST, SECOND, THIRD, OTHER)]


def variant(t, v, source=0, flags=0, **kwargs):
    return {"args": [DVAR, v, source], "setup": state(t, flags, **kwargs)}


VARIANTS = [variant(t, v, source, f) for t, v in TYPED
            for source, f in ((0, 0), (1, 2), (2, 0x2800), (3, 0x800), (1, 4))]
VARIANTS += [variant(t, v, current=v) for t, v in TYPED]
VARIANTS += [variant(7, pointer(p), 1, f, strings=aliases)
             for aliases in STRINGS[:-1] for p in (FIRST, SECOND, THIRD, OTHER) for f in (0, 2)]
VARIANTS += [variant(5, scalar(1), 0, f, allowed=mask, main=main)
             for f in (1, 0x200, 0x1000, 0x8000) for mask in (0, 1, ALL) for main in (False, True)]
VARIANTS += [variant(6, scalar(n), 0, 1, predicate=pred)
             for n in (-1337, -1, 0, 1, 3) for pred in (None, False, True)]
VARIANTS += [variant(5, scalar(11)), variant(9, vector(.1, .2, -.3)), variant(1, vector(float("nan"))),
             variant(5, scalar(1), 1, 4, external_flag=1), variant(5, scalar(1), 2, 4)]
CASES = [
    case("ValueInDomain", domain_inputs(), "bool"),
    case("ValuesEqual", equal_inputs(), "int"),
    effects("SetLatchedValue", WRITES),
    effects("UpdateResetValue", WRITES),
    effects("SetVariant", VARIANTS),
    effects("SetCommand", [{"args": [name, b"abc\0"], "setup": state(5, 1, current=scalar(7), autoexec=flag)}
                           for name in (b"test\0", b"new\0", b"fail\0") for flag in (0, 1)], command=True),
] + [effects(name, [{"args": [DVAR, b"\x8e" * 16, s], "setup": state(7, strings=aliases)}
                    for aliases in STRINGS for s in (FIRST, SECOND, THIRD, b"one\0", b"two\0", b"three\0", b"One\0")])
     for name in ("AssignCurrentStringValue", "AssignResetStringValue")]
