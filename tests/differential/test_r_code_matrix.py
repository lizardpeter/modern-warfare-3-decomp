"""gfx_d3d/r_state.cpp's code matrices: R_GetCodeMatrix (Store 1401FF8F0), the derivations it makes, R_Set3D
(140202190) and R_GetActiveWorldMatrix (140201840), with R_DrawStaticModel_SetPlacement (1401D5DF0), the model lighting
constants (1401EA350, 1401EA3C0) and R_OverrideGrayscaleImage (140200320).

The command buffer source state is in OBJECTS and compared whole: matrices, constants and versions. Every matrix is
asked for in every form with every mix of current and stale forms; nothing is faked, so the matrix arithmetic, its
order and which form is made from which all have to agree.
"""
import random
import struct

import fake_d3d9 as D

rng = random.Random(659)
SOURCE = D.OBJECTS + 0x1B0000
VIEW = D.OBJECTS + 0x1B2000
MODEL = D.OBJECTS + 0x1B3000
SIZE = 0x1820


def matrix():
    return [rng.uniform(-1, 1) for _ in range(12)] + [rng.uniform(-9000, 9000) for _ in range(3)] + [1.0]


def source_bytes(fresh=0.5, depth_hack=0, view_mode=0):
    data = bytearray(rng.randbytes(SIZE))
    for i in range(56):
        struct.pack_into("<16f", data, 0x40 * i, *matrix())
    struct.pack_into("<336f", data, 0xE00, *(rng.uniform(-4, 4) for _ in range(336)))
    for i in range(4):
        struct.pack_into("<16f", data, 0x1490 + 0x40 * i, *matrix())
    struct.pack_into("<20f", data, 0x1590, *(rng.uniform(-3000, 3000) for _ in range(20)))
    struct.pack_into("<4f", data, 0x15E0, *(rng.uniform(-3000, 3000) for _ in range(3)), 1.0)
    struct.pack_into("<16f3f", data, 0x15F0, *matrix(), *(rng.uniform(-3000, 3000) for _ in range(3)))
    for i in range(14):
        version = rng.choice((1, 2, 77, 0xFFFF))
        struct.pack_into("<H", data, 0x1754 + 2 * i, version)
        for form in range(4):
            current = rng.random() < fresh
            struct.pack_into("<H", data, 0x163C + 2 * (0x54 + 4 * i + form), version if current else version - 1)
    struct.pack_into("<QI", data, 0x1790, VIEW, depth_hack)
    struct.pack_into("<I", data, 0x17C0, view_mode)
    return bytes(data)


def world(**kwargs):
    source = source_bytes(**kwargs)
    view = struct.pack("<84f", *(v for _ in range(4) for v in matrix()), *(rng.uniform(-3000, 3000) for _ in range(20)))
    lookup = struct.pack("<16f", *matrix())
    model = struct.pack("<13f", *(rng.uniform(-3000, 3000) for _ in range(3)), *(rng.uniform(-1, 1) for _ in range(9)),
                        rng.uniform(0.1, 9)) + rng.randbytes(0x24)

    def run(w):
        w.write(SOURCE, source)
        w.write(VIEW, view)
        w.write(MODEL, model)
        w.write(0x14418F100, lookup)
        w.write(0x144440680, struct.pack("<f", 1.0 / 256))
        w.write(0x144431A88, struct.pack("<QQ", 0x1111, 0x2222))
        w.write(0x144431AA8, struct.pack("<Q", 0x3333))
    return run


def one(name, inputs, ret="void"):
    return {"name": name, "ret": ret, "builds": ["iw5mp_ship"], "inputs": inputs}


def derive(*args):
    return [{"args": [SOURCE, *args], "setup": world(fresh=f, depth_hack=h)} for f in (0, 0.5, 1) for h in (0, 1, 2)
            for _ in range(4)]


COLORS = [0, 0xFFFFFFFF, 0x80402010, 0xFF, 0xFF00, 0xFF0000, 0xFF000000] + [rng.randrange(1 << 32) for _ in range(30)]
CASES = [
    one("R_GetCodeMatrix", [{"args": [SOURCE, 0x54 + i, rng.randrange(4)], "setup": world(fresh=f, depth_hack=h)}
                            for i in range(56) for f in (0, 0.3, 0.6, 1) for h in (0, 2)], "uint64"),
    one("sub_1401FF010", derive()),
    one("R_DeriveViewProjectionMatrix", derive()),
    one("R_DeriveWorldViewMatrix", [i for n in range(3) for i in derive(n)]),
    one("R_DeriveWorldViewProjectionMatrix", [i for n in range(3) for i in derive(n)]),
    one("R_GenerateWorldOutdoorLookupMatrix", derive(SOURCE + 0x400) + derive(VIEW + 0x200)),
    one("R_Set3D", [{"args": [SOURCE], "setup": world(view_mode=v)} for v in (0, 1, 2, 3) for _ in range(5)]),
    one("R_GetActiveWorldMatrix", derive(), "uint64"),
    one("R_DrawStaticModel_SetPlacement", [{"args": [MODEL, SOURCE], "setup": world()} for _ in range(40)]),
    one("sub_1401EA350", [{"args": [struct.pack("<I", c), SOURCE], "setup": world()} for c in COLORS]),
    one("R_SetModelLightingCoordsForSource", [{"args": [h, SOURCE], "setup": world()}
                                              for h in (0, 1, 2, 63, 64, 65, 128, 4096, 0xFFFF, 0x80000000)]),
    one("R_OverrideGrayscaleImage", [{"args": [v, 0], "setup": world()} for v in (0, 1, 2, 3, -1)], "uint64"),
]
