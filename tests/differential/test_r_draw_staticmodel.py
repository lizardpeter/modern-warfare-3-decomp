"""gfx_d3d/r_draw_staticmodel.cpp: sub_1401D6FE0 (Store 1401D6FE0), a static model surface's index and vertex buffers,
and gfx_d3d/r_xsurface.cpp's XSurfaceGetVert0Size (1400F4640).

The zone lookups are the real ones (test_db_registry's g_zones); the state's prim cache is in OBJECTS and compared
with fake_d3d9's log.
"""
import random
import struct

import fake_d3d9 as D
from test_db_registry import zones_setup

rng = random.Random(255)
STATE = D.OBJECTS + 0x180000


def world(cached_ib, streams):
    def run(w):
        D.make_device(w)
        zones_setup(w)
        state = bytearray(0xBE0)
        struct.pack_into("<QQ", state, 0x110, D.DEVICE, cached_ib)
        for i, (stride, vb, offset) in enumerate(streams):
            struct.pack_into("<I4xQI", state, 0x128 + 0x18 * i, stride, vb, offset)
        w.write(STATE, bytes(state))
    return run


def inputs():
    out = []
    for _ in range(80):
        zone = rng.randrange(33)
        offset = rng.randrange(1 << 16) * 0x20
        surf = bytearray(0x30)
        surf[6] = zone
        struct.pack_into("<Q", surf, 0x10, 0x20000000 + 0x100000 * zone + rng.randrange(1 << 10) * 2)
        struct.pack_into("<Q", surf, 0x28, 0x10000000 + 0x100000 * zone + offset)
        ib = rng.choice((0, 0x10000000 + zone, 0x10000000 + (zone ^ 1)))
        s0 = rng.choice(((0x20, 0xB0000000 + zone, offset), (0x20, 0xB0000000 + zone, offset + 0x20), (0, 0, 0)))
        s1 = rng.choice(((0, 0, 0), (8, 0x1234, 0)))
        out.append({"args": [STATE, bytes(surf)], "setup": world(ib, (s0, s1))})
    return out


CASES = [
    {"name": "sub_1401D6FE0", "ret": "void", "builds": ["iw5mp_ship"], "inputs": inputs()},
    {"name": "XSurfaceGetVert0Size", "ret": "uint", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [0]}, {"args": [D.OBJECTS]}]},
]
