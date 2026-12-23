"""gfx_d3d/rb_query.cpp: RB_InitOcclusionQueries (Store 1401B7720), RB_AllocOcclusionQuery (1401B71C0) and
RB_AllocSunSpriteQueries (1401B84E0).

The slots start from noise, with any number of them taken; every slot and flag is in the image and compared. The
critical section calls and R_WarnOncePerFrame are logging fakes.
"""
import random
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

SLOTS, INITED, SUN, VIEWS = 0x1441905A0, 0x144190924, 0x144190968, 0x14442F468
POSITION = D.OBJECTS + 0x1000


def logged(name, args):
    regs = (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX)[:args]
    return lambda mu: D.log_line(mu, " ".join([name] + [f"{mu.reg_read(r) & 0xFFFFFFFF:#x}" for r in regs]))


FAKES = {"Sys_EnterCriticalSection": logged("enter", 1), "Sys_LeaveCriticalSection": logged("leave", 1),
         "R_WarnOncePerFrame": logged("warn", 2)}


def world(taken=(), inited=0, views=1, seed=1):
    slots = bytearray(random.Random(seed).randbytes(16 * 0x38))
    for i in range(16):
        slots[0x38 * i] = i in taken

    def run(w):
        D.make_device(w)
        w.write(SLOTS, bytes(slots))
        w.write(INITED, bytes([inited]))
        w.write(SUN, b"\x77" * (0x1C * 5))
        w.write(VIEWS, struct.pack("<I", views))
        w.write(POSITION, struct.pack("<3f", 1.5, -200.25, 3e7))
    return run


TAKEN = [(), (0,), (1, 2), tuple(range(15)), tuple(i for i in range(16) if i != 6), tuple(range(16))]

CASES = [
    {"name": "RB_InitOcclusionQueries", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [], "setup": world((3,), inited)} for inited in (0, 1)]},
    {"name": "RB_AllocOcclusionQuery", "ret": "ushort", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [client, position, flag, ("f", bias)], "setup": world(taken, 1)}
                for taken in TAKEN for client, bias in ((0, 0.0), (3, -0.125)) for position in (0, POSITION)
                for flag in (0, 1)]},
    {"name": "RB_AllocSunSpriteQueries", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [], "setup": world(taken, 1, views)} for taken in TAKEN for views in (0, 1, 4)]},
]
