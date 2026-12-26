"""universal/dvar.cpp: Dvar_RegisterBool (Store 140313FB0), Dvar_RegisterFloat (140314390) and Dvar_ClearModified
(1403130D0) against the reconstruction.

Dvar_FindMalleableVar finds the dvar or not as the input says; Dvar_RegisterNew and Dvar_Reregister are fakes. All
three are observed: the name, type and flags, and the value and range passed by address are compared by what they
point to (the bool's whole first dword, the float's value, the range's min and max). The thread's modified-flags word
(+0x28 of the TLS block) is compared as a write.
"""
import random
import struct

from harness import OBJECTS

rng = random.Random(1405)
FOUND = OBJECTS + 0x10      # u32: whether Dvar_FindMalleableVar finds the dvar
DVAR = OBJECTS + 0x40       # the dvar it finds
NEW = OBJECTS + 0x100       # the dvar Dvar_RegisterNew makes

NAMES = [b"r_vsync", b"R_VSYNC", b"cg_fov", b"cg_fovScale", b"CG_FOVSCALE", b"cg_fovScaleX", b"sys_smp_allowed",
         b"com_timescale", b"x"]
FLAGS = [0, 1, 3, 4, 0x44, 0x204C, 0x2000, 0x10004, 0xFFFFFFFF]
FAKES = {"Dvar_FindMalleableVar": lambda mu: DVAR if mu.mem_read(FOUND, 1)[0] else 0,
         "Dvar_RegisterNew": lambda mu: NEW, "Dvar_Reregister": lambda mu: 0}
OBSERVE = {"Dvar_FindMalleableVar": "s", "Dvar_RegisterNew": "sbides", "Dvar_Reregister": "qsbides"}


def found(flag):
    return lambda w: w.write(FOUND, bytes([flag]))


def bool_inputs():
    out = []
    for name in NAMES:
        for value in (0, 1):
            for f in (0, 1):
                out.append({"args": [name + b"\0", value, rng.choice(FLAGS), b"desc\0"], "setup": found(f)})
    return out


def float_inputs():
    out = []
    for name in NAMES:
        for f in (0, 1):
            v, lo, hi = rng.choice([(1.0, 0.2, 2.0), (65.0, 65.0, 80.0), (0.5, -1.0, 1e9), (0.0, 0.0, 0.0)])
            out.append({"args": [name + b"\0", ("f", v), ("f", lo), ("f", hi), rng.choice(FLAGS), b"desc\0"],
                        "setup": found(f)})
    return out


CASES = [
    {"name": "Dvar_RegisterBool", "ret": "uint64", "builds": ["iw5mp_ship"], "fakes": FAKES, "observe": OBSERVE,
     "inputs": bool_inputs()},
    {"name": "Dvar_RegisterFloat", "ret": "uint64", "builds": ["iw5mp_ship"], "fakes": FAKES, "observe": OBSERVE,
     "inputs": float_inputs()},
]


CASES += [{"name": "Dvar_ClearModified", "ret": "void", "builds": ["iw5mp_ship"],
           "inputs": [{"args": [DVAR], "setup": lambda w, b=b: w.write(DVAR, bytes(range(b, b + 0x20)))}
                      for b in (0, 1, 0x80)]}]


# Preserve pre-existing bits in the TLS word, even for zero flags. Win64 leaves padding
# and inactive bytes in DvarValue and DvarLimits unspecified.
def registration(kind, signature, values):
    from harness import TLS_BLOCK

    def setup(w, exists, choices):
        w.u8(FOUND, exists)
        w.u32(TLS_BLOCK + 0x28, 0x83008000)
        for i in range(choices):
            w.ptr(ENUM + 8 * i, w.cstr(str(i)))
        w.ptr(ENUM + 8 * choices, 0)

    def enum_domain(mu, address):
        # Do not compare the four padding bytes between the count and the pointer.
        return struct.unpack("<i4xQ", mu.mem_read(address, 16))

    inputs = []
    for i, (args, choices) in enumerate(values):
        for exists in (0, 1):
            inputs.append({"args": [b"test_dvar\0", *args, FLAGS[i % len(FLAGS)], b"test description\0"],
                           "setup": lambda w, e=exists, n=choices: setup(w, e, n)})
    fields = ("d", enum_domain) if kind == "Enum" else tuple(signature)
    args = (*"sbi", *fields, "s")
    observe = dict(OBSERVE, Dvar_RegisterNew=args, Dvar_Reregister=("q", *args))
    CASES.append({"name": "Dvar_Register" + kind, "ret": "uint64", "builds": ["iw5mp_ship"],
                  "fakes": FAKES, "observe": observe, "inputs": inputs})


ENUM = OBJECTS + 0x300
registration("Enum", None, [([ENUM, index], n) for n in (0, 1, 4, 31) for index in (-1, 0, n - 1, n)])
registration("String", "ev", [([s], 0) for s in (b"\0", b"value\0", b"long" * 128 + b"\0")])
registration("Int", "de", [([v, lo, hi], 0) for lo, hi in ((-2**31, 2**31 - 1), (-5, 15), (0, 0))
                           for v in (lo, hi, 0, -1, 1)])
VECTORS = [(0., -0., 0.5, 1.), (0.1, 0.2, 0.3, 0.4), (-1., 1.5, 0.75, 100.),
           (float("inf"), -float("inf"), float("nan"), -0.)]
for kind, size, signature in (("Vec2", 2, "ee"), ("Vec3", 3, "te"), ("Vec4", 4, "ve"), ("Vec3Color", 3, "te")):
    registration(kind, signature, [([("f", x) for x in vec[:size] + bounds], 0)
                                   for vec in VECTORS
                                   for bounds in (((1.,), (4.,), (0.,)) if kind == "Vec3Color" else
                                                  ((-1., 1.), (0., 4.), (-0., 0.)))])
# Include inputs on both sides of the Store's +0.001 before rounding.
registration("Color", "dv", [([("f", x) for x in vec], 0) for vec in VECTORS +
                             [tuple((i + d) / 255 for d in (.498, .499, .4995, .5)) for i in range(0, 255, 7)]])
