"""Store far-plane selection and the three clear color paths: zero, fog and dvar.
The two clients use deliberately different colors and densities. Observe the
clock, including when neither the mode nor the fog needs an alternating color.
"""
import struct

from harness import SCRATCH

DVAR = SCRATCH + 0x100
OUT = SCRATCH + 0x400
CLOCK = SCRATCH + 0x420
FAR = (0.0, -0.0, -1.0, 0.25, 1024.0, float("inf"))


def world(zfar, cull, mode=0, developer=0, density=0.0, time=0):
    def setup(w):
        for i, (address, value) in enumerate(((0x14442EBB0, struct.pack("<f", zfar)), (0x14442ED90, struct.pack("<i", mode)),
                                               (0x14442F0A0, struct.pack("<i", developer)),
                                               (0x14442ED98, bytes([255, 124, 39, 0])),
                                               (0x14442EDA0, bytes([1, 0, 77, 9])))):
            dvar = DVAR + i * 0x40
            w.write(address, struct.pack("<Q", dvar))
            w.write(dvar, bytes(16) + value + bytes(12))
        w.write(0x144425D08, struct.pack("<f", cull))
        w.write(0x144431F6C, struct.pack("<4B4xf", 5, 95, 245, 4, density))
        w.write(0x1444320BC, struct.pack("<4B4xf", 189, 3, 17, 255, 0.0 if density else 1.0))
        w.write(OUT, b"\x7D" * 32)
        w.write(CLOCK, struct.pack("<I", time))
    return setup


def now(mu):
    return struct.unpack("<I", mu.mem_read(CLOCK, 4))[0]


CASES = [
    dict(name="R_GetFarPlaneDist", builds=["iw5mp_ship"], ret="float",
         inputs=[dict(args=[], setup=world(z, c)) for z in FAR for c in FAR]),
    dict(name="sub_140208E80", builds=["iw5mp_ship"], ret="bool", fakes={"Sys_Milliseconds": now},
         observe={"Sys_Milliseconds": ""},
         inputs=[dict(args=[OUT, client], setup=world(z, c, mode, dev, density, ms))
                 for z, c in ((0.0, 0.0), (-0.0, 64.0), (1024.0, 0.0)) for mode in (-1, 0, 1, 2, 3, 4, 5)
                 for dev in ((0, 1) if mode == 1 else (0,)) for density in (0.0, 0.005, float("nan"))
                 for client in (0, 1) for ms in (511, 512)]),
]
