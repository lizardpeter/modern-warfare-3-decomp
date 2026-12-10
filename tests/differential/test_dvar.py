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
