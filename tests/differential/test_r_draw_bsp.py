"""gfx_d3d/r_draw_bsp.cpp: R_SetStreamsForBspSurface (Store 1401D3B00), a world surface's vertex streams.

The prim state is in OBJECTS, so its stream cache is compared along with fake_d3d9's log of SetStreamSource calls.
g_worldDraw points at a scratch GfxWorldDraw with two distinct vertex buffer handles. Every vertex declaration type
of g_layerDataStride (0..15: types 0-2 and 14-15 have no layer data) meets a cache that already matches stream 0,
stream 1, both, or neither.
"""
import random
import struct

import fake_d3d9 as D

rng = random.Random(174)
PRIM = D.OBJECTS + 0x180000
WORLD_DRAW = 0x144432650
STRIDES = (0, 0, 0, 8, 12, 16, 20, 24, 24, 28, 32, 32, 36, 40, 0, 0)
WORLD_VB, LAYER_VB = 0x77770000, 0x55550000


def setup_for(decl, layer, first, cache):
    def run(w):
        D.make_device(w)
        w.write(WORLD_DRAW, struct.pack("<Q", w.alloc(bytes(0x78) + struct.pack("<QQQ", WORLD_VB, 0, LAYER_VB))))
        prim = bytearray(0x50)
        struct.pack_into("<Q", prim, 0, D.DEVICE)
        struct.pack_into("<i", prim, 0x10, decl)
        for i, (stride, vb, offset) in enumerate(cache):
            struct.pack_into("<I4xQI", prim, 0x18 + 0x18 * i, stride, vb, offset)
        w.write(PRIM, bytes(prim))
    return run


def inputs():
    out = []
    for decl in range(16):
        layer, first = rng.randrange(1 << 20), rng.randrange(1 << 16)
        s0 = (0x2C, WORLD_VB, first * 0x2C & 0xFFFFFFFF)
        s1 = (STRIDES[decl], LAYER_VB, layer) if STRIDES[decl] else (0, 0, 0)
        other = (0x10, 0x1234, 4)
        for cache in ((s0, s1), (s0, other), (other, s1), (other, other), ((0, 0, 0), (0, 0, 0))):
            tris = struct.pack("<Ii", layer, first)
            out.append({"args": [PRIM, tris], "setup": setup_for(decl, layer, first, cache)})
    return out


CASES = [{"name": "R_SetStreamsForBspSurface", "ret": "void", "builds": ["iw5mp_ship"], "inputs": inputs()}]
