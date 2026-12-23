"""gfx_d3d/r_video_convert.cpp: sub_14021C3D0 (the video conversion's resources) and sub_14021BF30 (the conversion and
its read-back), against fake_d3d9's device.

Planes and the read-back surface's pixels are in compared memory, starting from noise; sizes with odd widths and
heights and empty ones; a lock whose pitch isn't the row (which the original ignores). operator new is a logging fake;
R_InitCmdBufState runs for real.
"""
import random
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

STATE = 0x1448D0E40
G_STATE = 0x144191090
PLANES, PIXELS = D.OBJECTS + 0x1000, D.OBJECTS + 0x8000
HEAP_NEXT = [0]


def operator_new(mu):
    size = mu.reg_read(X.UC_X86_REG_RCX)
    D.log_line(mu, f"operator new {size:#x}")
    HEAP_NEXT[0] += 0x100000
    return 0x7000000000 + HEAP_NEXT[0]


def init_world(width, height):
    def run(w):
        HEAP_NEXT[0] = 0
        D.make_device(w)
        D.make_objects(w, 6)
        D.make_buffers(w, 1)
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        w.write(D.BUFFER_MEMORY, b"\xEE" * 0x80)
        w.write(STATE, struct.pack("<iii", 0, width, height) + bytes(0x54))
    return run


def convert_world(width, height, padding, seed):
    rng = random.Random(seed)
    pixels, planes = rng.randbytes(0x4000), rng.randbytes(0x3000)

    def run(w):
        D.make_device(w)
        o = D.make_objects(w, 10, locks={2: (PIXELS, width * 4 + padding, 0)})
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        w.write(0x144760E00, b"".join(struct.pack("<QQQII", 0, 0xC0100000 + i, 0, 64, 64) for i in range(3)))
        w.write(PIXELS, pixels)
        w.write(PLANES, planes)
        # the conversion's own objects are the last seven, the surfaces the calls get are the first three
        w.write(STATE, struct.pack("<iii4x3Q7Q", 1, width, height, PLANES, PLANES + 0x1000, PLANES + 0x2000, *o[3:10]))
        w.write(G_STATE, rng_state)
        w.write(G_STATE + 0x110, struct.pack("<Q", D.DEVICE))
        w.write(0x144432698, struct.pack("<II", 16, 4))
        for va in (0x14442EBC8, 0x14442EBD0, 0x14442EBD8):  # the r_polygonOffset dvars R_InitCmdBufState reads
            w.write(va, struct.pack("<Q", w.alloc(bytes(0x10) + struct.pack("<f", -1.0) + bytes(0x40))))
    return run


rng_state = random.Random(9).randbytes(0xBE0)

CASES = [
    {"name": "sub_14021C3D0", "ret": "void", "builds": ["iw5mp_ship"], "fakes": {"??2@YAPEAX_K@Z": operator_new},
     "inputs": [{"args": [], "setup": init_world(*size)}
                for size in ((1280, 720), (854, 480), (3, 3), (0, 0), (-3, 5), (0x10000, 0xC000))]},
    {"name": "sub_14021BF30", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [], "setup": convert_world(width, height, padding, width * 100 + height + padding)}
                for width, height in ((2, 2), (16, 8), (32, 18), (7, 6), (10, 5), (1, 1), (0, 4), (4, 0), (-2, 4), (4, -2))
                for padding in (0, 64)]},
]


# sub_14021C6D0 (14021C6D0): everything released once, or nothing was made.
def end_world(inited):
    def run(w):
        convert_world(16, 8, 0, 1)(w)
        w.write(STATE, bytes([inited]))
    return run


CASES += [{"name": "sub_14021C6D0", "ret": "void", "builds": ["iw5mp_ship"],
           "fakes": {"sub_14043AD38": D.logged("operator delete", "q")},
           "inputs": [{"args": [], "setup": end_world(i)} for i in (0, 1)]}]
