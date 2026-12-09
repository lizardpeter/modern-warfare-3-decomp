"""win32/win_shared.cpp: Sys_Milliseconds (Store 14033CFE0) on scripted timeGetTime values.

timeGetTime answers from a script in OBJECTS (each call the next value); the first call's base, the time-stamp
counter's base and the flag are the exe's globals, compared directly, with and without a base already set, across
the 32-bit wrap.
"""
import struct

from unicorn import x86_const as X

from harness import OBJECTS

SCRIPT = OBJECTS + 0x100  # u32 index, then the values
FLAG, BASE, COUNTER = 0x148A8CD5C, 0x148A8CD60, 0x148A8CD68


def time_get_time(m, mu):
    i = struct.unpack("<I", bytes(mu.mem_read(SCRIPT, 4)))[0]
    v = struct.unpack("<I", bytes(mu.mem_read(SCRIPT + 4 + 4 * i, 4)))[0]
    m.program_write(SCRIPT, struct.pack("<I", i + 1))
    mu.reg_write(X.UC_X86_REG_RAX, v)


def case(values, initialized, base=0):
    def run(w):
        w.write(SCRIPT, struct.pack(f"<I{len(values)}I", 0, *values))
        w.u32(FLAG, initialized)
        w.u32(BASE, base)
        w.u64(COUNTER, 0x1234)
    return {"args": [], "setup": run}


INPUTS = [case([1000, 1000], 0), case([1000, 1007], 0), case([0xFFFFFFF0, 0x10], 0),
          case([5000], 1, 1000), case([500], 1, 1000), case([0x10], 1, 0xFFFFFFF0), case([0], 1, 0),
          case([0x80000005], 1, 5), case([12345678], 1, 12345000)]

CASES = [
    {"name": "Sys_Milliseconds", "ret": "uint", "builds": ["iw5mp_ship"],
     "imports": {"winmm.dll!timeGetTime": (time_get_time, 0)}, "inputs": INPUTS},
]
