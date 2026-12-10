"""gfx_d3d/rb_backend.cpp: R_CheckDvarModified (Store 1401D7100) and RB_BeginFrame (1401A8B60).

The five r_texFilter dvars changed or not in every combination (the first changed one is cleared, R_SetTexFilter
runs once), dx's stopUpdatingSamplers on and off, hi-res shots, and a command-only frame. R_SetTexFilter,
sub_1401BC8F0 and sub_1401C2DB0 are logging fakes; the dvars, dx and the back end's globals are compared.
"""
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
