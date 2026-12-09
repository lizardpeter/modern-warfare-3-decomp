"""client_mp/cl_main_mp.cpp: CL_RunOncePerClientFrame (Store 1400CF880).

Live_Frame, R_SyncGpu and IN_Frame are logged fakes; cls's frame fields, com_frameTime, old_com_frameTime,
frame_msec and the first-frame flag are the exe's globals, compared directly. Inputs cover both flags of cls, the first
frame, frame_msec's clamps (0, 1, 200, 201, a wrap) and fractional frametime_base.
"""
import random
import struct

rng = random.Random(4151)

CLS = 0x141128D10
COM_FRAMETIME, OLD_COM_FRAMETIME, FRAME_MSEC, LIVE_HACK = 0x144AC55E4, 0x140E1EB74, 0x140E1EB70, 0x1411D0B48


def case(msec, base, now, old, gpu=0, inp=0, hack=1, realtime=1000):
    def run(w):
        w.u32(COM_FRAMETIME, now)
        w.u32(OLD_COM_FRAMETIME, old)
        w.u32(FRAME_MSEC, 77)
        w.u32(LIVE_HACK, hack)
        w.u32(CLS + 0x118, 0xAA)
        w.f32(CLS + 0x11C, 9.5)
        w.u32(CLS + 0x120, realtime)
        w.u8(CLS + 0x124, gpu)
        w.u8(CLS + 0x125, inp)
    return {"args": [msec, ("f", base)], "setup": run}


def inputs():
    out = [case(7, 1.0, 1007, 1000), case(0, 0.0, 1000, 1000), case(3, 0.5, 1001, 1000),
           case(200, 1.0, 1200, 1000), case(250, 1.0, 1201, 1000), case(5, 1.0, 5, 0xFFFFFFFE),
           case(5, 1.0, 1000, 1005), case(7, 1.0, 1007, 1000, gpu=1), case(7, 1.0, 1007, 1000, inp=1),
           case(7, 1.0, 1007, 1000, gpu=1, inp=1), case(7, 1.0, 1007, 1000, hack=0),
           case(-3, 1.0, 1000, 1003, realtime=-5)]
    for _ in range(60):
        old = rng.randrange(0, 2**32)
        out.append(case(rng.randrange(-5, 300), rng.choice([1.0, 0.25, 2.0, 0.0]), (old + rng.randrange(0, 400)) % 2**32,
                        old, gpu=rng.randrange(2), inp=rng.randrange(2), hack=rng.randrange(2),
                        realtime=rng.randrange(-2**31, 2**31)))
    return out


FAKES = {"Live_Frame": lambda mu: 0, "R_SyncGpu": lambda mu: 0, "IN_Frame": lambda mu: 0}
OBSERVE = {"Live_Frame": "i", "R_SyncGpu": "q", "IN_Frame": ""}

CASES = [
    {"name": "CL_RunOncePerClientFrame", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "observe": OBSERVE, "inputs": inputs()},
]
