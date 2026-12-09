"""cgame_mp/cg_ents_mp.cpp: CG_SetFrameInterpolation (Store 140092050).

Two snapshots in OBJECTS (serverTime at +0x3314), cg.snap and cg.nextSnap pointing at them, cg.time and the demo jump
flag (a fake) varied: zero spans, cg.time before, inside and past the span, wraps, both signs.
"""
import random
import struct

from harness import OBJECTS

rng = random.Random(734)

CG = 0x1405BD0B0
SNAP, NEXT = OBJECTS + 0x1000, OBJECTS + 0x8000
JUMP = OBJECTS + 0x10


def case(snap, nxt, time, jump=0):
    def run(w):
        w.write(SNAP + 0x3314, struct.pack("<i", snap))
        w.write(NEXT + 0x3314, struct.pack("<i", nxt))
        w.ptr(CG + 0x3370, SNAP)
        w.ptr(CG + 0x3378, NEXT)
        w.write(CG + 0x6B200, struct.pack("<i", time))
        w.f32(CG + 0x6B1F8, 0.123)
        w.u8(JUMP, jump)
    return {"args": [0], "setup": run}


def jump(mu):
    return bytes(mu.mem_read(JUMP, 1))[0]


def inputs():
    out = [case(1000, 1050, 1025), case(1000, 1050, 1000), case(1000, 1050, 1050), case(1000, 1050, 1075),
           case(1000, 1050, 990), case(1000, 1000, 1000), case(1000, 1000, 1010), case(1050, 1000, 1025),
           case(1000, 1050, 1025, jump=1), case(1000, 1000, 1000, jump=1), case(2**31 - 10, -2**31 + 40, 2**31 - 1),
           case(-100, -50, -75), case(0, 7, 3), case(0, 50, 2**31 - 1)]
    for _ in range(80):
        s = rng.randrange(-2**31, 2**31 - 1000)
        n = s + rng.choice([0, 1, 50, 100, rng.randrange(1, 1000)])
        out.append(case(s, n, s + rng.randrange(-60, 200), jump=int(rng.random() < 0.1)))
    return out


CASES = [
    {"name": "CG_SetFrameInterpolation", "ret": "void", "builds": ["iw5mp_ship"],
     "fakes": {"CL_Demo_GetJumpTimeFlag": jump}, "inputs": inputs()},
]
