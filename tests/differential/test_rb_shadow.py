"""gfx_d3d/r_draw_sunshadow.cpp and rb_spotshadow.cpp: R_DrawSunShadowMapCallback (Store 1401D6120) and
R_DrawSpotShadowMapCallback (1401B8C70).

The shadow map's target, with or without a target change; the clear; the depth bias from each callback's own dvars
with and without slope scaled bias; the scissor of each sun partition; the clearing quad. R_ClearScreen, the target
and the scissor run for real; R_DrawSurfs_Unsorted and R_DrawQuadMesh log their arguments (the context by value).
"""
import struct

from unicorn import x86_const as X

import fake_d3d9 as D
from test_rb_backend import G_SOURCE, G_STATE

DVARS = D.OBJECTS + 0x2000
SHADOW = D.OBJECTS + 0x3000   # the spot shadow, or the sun shadow partition
VIEW_PARMS = D.OBJECTS + 0x4000
DRAW_LIST = 0xD0A71157
MATERIAL, MESH = 0xC0400000, 0xC0500000
POINTERS = {"sun scale": 0x14442EEE8, "sun bias": 0x14442EEE0, "spot scale": 0x14442EEF8, "spot bias": 0x14442EEF0,
            "spot scale 10": 0x14442EF08, "spot bias 10": 0x14442EF00}
VALUES = {"sun scale": 2.0, "sun bias": 0.125, "spot scale": 2.5, "spot bias": 0.3, "spot scale 10": 7.75,
          "spot bias 10": 31.9}


def with_context(name, *registers):
    def fake(mu):
        source, state = struct.unpack("<QQ", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RCX), 16)))
        D.log_line(mu, f"{name} {source:#x} {state:#x} " + " ".join(f"{mu.reg_read(r):#x}" for r in registers))
    return fake


FAKES = {"R_DrawSurfs_Unsorted": with_context("R_DrawSurfs_Unsorted", X.UC_X86_REG_RDX),
         "R_DrawQuadMesh": with_context("R_DrawQuadMesh", X.UC_X86_REG_RDX, X.UC_X86_REG_R8)}


def base(w, target, slope, depth_texture, values):
    D.make_device(w)
    w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
    w.write(0x144760E00, b"".join(struct.pack("<QQQII", 0, 0xC0100000 + i, 0xC0200000 + i, 512 + i, 1024 + i)
                                  for i in range(16)))
    for i, (name, va) in enumerate(POINTERS.items()):
        w.write(DVARS + 0x40 * i, bytes(0x10) + struct.pack("<f", values[name]) + bytes(0x2C))
        w.write(va, struct.pack("<Q", DVARS + 0x40 * i))
    w.write(0x14442F435, bytes([slope]))
    w.write(0x14442F424, bytes([depth_texture]))
    w.write(0x144431B08, struct.pack("<Q", MATERIAL))
    w.write(0x14418F160, struct.pack("<f", 1.0))
    w.write(G_STATE + 0x110, struct.pack("<Q", D.DEVICE))
    w.write(G_STATE + 0xBD8, struct.pack("<i", target))
    w.write(VIEW_PARMS, struct.pack("<84f", *(i * 0.75 - 9 for i in range(84))))
    w.write(G_SOURCE + 0x1790, struct.pack("<Q", VIEW_PARMS))  # the 3D view R_Set3D copies the matrices of
    w.write(G_SOURCE + 0x180C, struct.pack("<iii", 0, 512, 1024))
    w.write(G_SOURCE + 0x17F8, struct.pack("<4i", 0, 0, 512, 512))


def spot(target, clear, slope, depth_texture, old, values):
    def run(w):
        base(w, old, slope, depth_texture, values)
        w.write(SHADOW, bytes(0x1D0) + struct.pack("<iiiiiiQ", target, 9, 9, 9, 9, clear, MESH))
    return run


def sun(old, slope, values):
    def run(w):
        base(w, old, slope, 0, values)
        w.write(SHADOW, struct.pack("<4i", 1, 2, 510, 509) + struct.pack("<4i", 77, 78, 79, 80))
    return run


CONTEXT = struct.pack("<QQ", G_SOURCE, G_STATE)
ODD = {name: v * 1.1 + 0.01 for name, v in VALUES.items()}
ZERO = {name: 0.0 for name in VALUES}
CASES = [
    {"name": "R_DrawSpotShadowMapCallback", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [struct.pack("<QQ", SHADOW, DRAW_LIST), CONTEXT],
                 "setup": spot(target, clear, slope, depth_texture, old, values)}
                for target in (9, 10, 11) for clear in (0, 1, 256) for slope in (0, 1) for depth_texture in (0, 1)
                for old, values in ((16, VALUES), (target, ODD), (1, ZERO))]},
    {"name": "R_DrawSunShadowMapCallback", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [struct.pack("<iiQQii", index, 0, SHADOW, DRAW_LIST, size, target), CONTEXT],
                 "setup": sun(old, slope, values)}
                for index in (0, 1, 3, -1) for size in (512, 1024) for target in (9, 12) for slope in (0, 1)
                for old, values in ((16, VALUES), (target, ODD), (1, ZERO))]},
]
