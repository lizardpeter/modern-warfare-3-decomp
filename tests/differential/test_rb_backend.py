"""gfx_d3d/rb_backend.cpp: R_CheckDvarModified (Store 1401D7100) and RB_BeginFrame (1401A8B60).

The five r_texFilter dvars changed or not in every combination (the first changed one is cleared, R_SetTexFilter
runs once), dx's stopUpdatingSamplers on and off, hi-res shots, and a command-only frame. R_SetTexFilter,
sub_1401BC8F0 and sub_1401C2DB0 are logging fakes; the dvars, dx and the back end's globals are compared.
"""
import random
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

DVARS = D.OBJECTS + 0x2000
TEX_FILTER = (0x14442EB10, 0x14442EB18, 0x14442EB20, 0x14442EB28, 0x14442EB30)
DATA = D.OBJECTS + 0x100000 - 0x41A70  # the back end data's flags land just below the device log


def logged(name):
    return lambda mu: D.log_line(mu, f"{name} {mu.reg_read(X.UC_X86_REG_RCX) & 0xFFFFFFFF:#x}")


FAKES = {"R_SetTexFilter": logged("R_SetTexFilter"), "sub_1401BC8F0": logged("sub_1401BC8F0"),
         "sub_1401C2DB0": logged("sub_1401C2DB0")}


def world(modified_mask, stop, hires, flags):
    def run(w):
        D.make_device(w)
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        for i, va in enumerate(TEX_FILTER):
            dvar = DVARS + 0x40 * i
            w.write(dvar, struct.pack("<QIBB2x", 0, 0, 0, modified_mask >> i & 1) + bytes(0x30))
            w.write(va, struct.pack("<Q", dvar))
        scale = DVARS + 0x200
        w.write(scale, bytes(0x10) + struct.pack("<f", 0.625) + bytes(0x2C))
        w.write(0x14442ED50, struct.pack("<Q", scale))
        w.write(0x1444326B8 + 0x3568, bytes([stop, 0]))
        w.write(0x1444324F0, struct.pack("<i", hires))
        w.write(0x14442F454, struct.pack("<i", 41))
        w.write(0x14418F0C8, struct.pack("<Ii", 30, 12))
        w.write(0x14418F160, struct.pack("<f", 1.0))
        w.write(DATA + 0x41A68, struct.pack("<I", flags))
    return run


CASES = [
    {"name": "R_CheckDvarModified", "ret": "bool", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [DVARS], "setup": world(m, 0, 0, 1)} for m in (0, 1)]},
    {"name": "RB_BeginFrame", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [DATA], "setup": world(m, stop, hires, flags)}
                for m in range(32) for stop in (0, 1) for hires, flags in ((0, 1), (1, 1), (0, 0), (0, 3))
                if m in (0, 1, 2, 4, 8, 16, 31) or stop == 0 and hires == 0 and flags == 1]},
]


# sub_1401DE540: forced or not, the frame data's end-of-scene flag, a scene open or not, a device or not.
END_FAKES = {n: logged(n) for n in ("sub_1401F3630", "sub_1401F5560", "sub_1401FBB30", "sub_1401FBB40",
                                    "sub_1401B00F0", "sub_1401FBB80", "sub_1401E04D0")}


def end_world(data, end_scene, in_scene, device):
    def run(w):
        D.make_device(w)
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE if device else 0))
        w.write(0x144440B80, struct.pack("<Q", DATA if data else 0))
        w.write(DATA + 0x41A80, struct.pack("<i", end_scene))
        w.write(0x1444326B8 + 0x3568, bytes([0, in_scene]))
        w.write(0x144435C88, struct.pack("<i", 77))
        w.write(0x144435C9C, struct.pack("<i", 70))
        w.write(0x14442F404, struct.pack("<i", 69))
    return run


CASES += [{"name": "sub_1401DE540", "ret": "void", "builds": ["iw5mp_ship"], "fakes": END_FAKES,
           "inputs": [{"args": [force], "setup": end_world(data, end, scene, device)}
                      for force in (0, 1) for data in (0, 1) for end in (0, 1) for scene in (0, 1) for device in (0, 1)]}]


# RB_SaveScreenCmd (1401ACC60) and RB_SetGammaRamp (1401ACFA0), on the global command buffer state and source.
G_STATE, G_SOURCE = 0x144191090, 0x144191C70
TIMES = 0x144431D48
COMMAND = D.OBJECTS + 0x3000


def save_world(slot, saved, now, tess, target):
    def run(w):
        D.make_device(w)
        objects = D.make_objects(w, 3)
        w.write(0x144760E00, b"".join(struct.pack("<QQQII", D.OBJECTS + 0x3200 if i == 0 else 0, 0xC0100000 + i, 0, 64, 64)
                                      for i in range(20)))
        w.write(D.OBJECTS + 0x3200, struct.pack("<Q", objects[2]) + bytes(32))
        w.write(TIMES, struct.pack("<8i", *(saved if i == slot else -1 for i in range(8))))
        w.write(G_SOURCE + 0x17C8, struct.pack("<i", now))
        w.write(G_STATE + 0x110, struct.pack("<Q", D.DEVICE))
        w.write(G_STATE + 0xBD8, struct.pack("<i", target))
        w.write(0x14418F0CC, struct.pack("<i", tess))
        w.write(COMMAND, struct.pack("<HHi", 9, 0x10, slot))
        w.write(COMMAND + 0x100, struct.pack("<Q", COMMAND))
    return run


def gamma_world(w):
    D.make_device(w)
    w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
    w.write(0x144435C24, struct.pack("<I", 2))


CASES += [
    {"name": "RB_SaveScreenCmd", "ret": "void", "builds": ["iw5mp_ship"], "fakes": {"RB_EndTessSurface": logged("tess")},
     "inputs": [{"args": [COMMAND + 0x100], "setup": save_world(slot, saved, 500, tess, target)}
                for slot in (0, 3) for saved in (499, 500) for tess in (0, 6) for target in (1, 7)]},
    {"name": "RB_SetGammaRamp", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [struct.pack("<256H", *((i * step + 7) & 0xFFFF for i in range(256)))], "setup": gamma_world}
                for step in (0, 1, 257)]},
]


# RB_StretchRawCmd (1401ADBA0): the picture's rows into the locked surface (whose pitch is the row or longer), then the
# stretch over the command's rectangle; empty pictures, negative places, and a surface that can't be made.
RAW_PIXELS, RAW_SURFACE = D.OBJECTS + 0x4000, D.OBJECTS + 0x6000


def raw_world(cols, rows, padding, rect, result, seed):
    pixels = random.Random(seed).randbytes(max(cols, 0) * max(rows, 0) * 4 + 16)

    def run(w):
        D.make_device(w)
        D.make_objects(w, 1, result, locks={0: (RAW_SURFACE, cols * 4 + padding, 0)})
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        w.write(0x144760E00, b"".join(struct.pack("<QQQII", 0, 0xC0100000 + i, 0, 64, 64) for i in range(3)))
        w.write(RAW_PIXELS, pixels)
        w.write(RAW_SURFACE, b"\xA5" * 0x1000)
        w.write(COMMAND, struct.pack("<HH6iiQ", 11, 0x28, *rect, cols, rows, 0, RAW_PIXELS))
        w.write(COMMAND + 0x100, struct.pack("<Q", COMMAND))
    return run


CASES += [
    {"name": "RB_StretchRawCmd", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [COMMAND + 0x100], "setup": raw_world(cols, rows, padding, rect, result, cols * 100 + rows)}
                for cols, rows in ((1, 1), (16, 9), (7, 12), (0, 4), (4, 0), (-3, 2), (3, -2))
                for padding in (0, 4, 36) for rect in ((0, 0, 1280, 720), (-20, 35, 100, -7))
                for result in (0, 0x8876017C) if not result or padding == 0]},
]
