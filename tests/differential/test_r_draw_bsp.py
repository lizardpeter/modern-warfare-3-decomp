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


# R_DrawTrianglesLit (1401D3780) and the pre-tessellated surface draws R_DrawBspDrawSurfsLitPreTess (1401B9F10) and
# R_DrawBspDrawSurfsPreTess (1401B9D40). Surfaces, textures and materials are in scratch, the state, the walks' cursors
# and the draw stream in OBJECTS (compared). Everything these call runs for real, down to fake_d3d9's device and index
# buffers, whose contents are compared too.
STATE = D.OBJECTS + 0x180000
SOURCE = D.OBJECTS + 0x1B0000
CONTEXT = D.OBJECTS + 0x1E0000
ITER = D.OBJECTS + 0x1E0100
STREAM = D.OBJECTS + 0x1E0200
DYN = D.OBJECTS + 0x1E0300        # the current dynamic index buffer record, when it isn't the pool's first
TEXTURES = D.OBJECTS + 0x1E1000   # three tables of 256 textures: reflection probes, primary and secondary lightmaps
WORLD = 0x144431BB0
MATERIAL_POOL = 0x1414D5308
SORTED_MATERIALS = 0x14442F500
DECODE_SAMPLER = 0x1447FF770


def texture_at(table, index):
    return TEXTURES + 0x800 * table + 8 * index


def bsp_world(w):
    """The device, and g_worldDraw with its vertex buffers and texture tables."""
    D.make_device(w)
    w.write(TEXTURES, b"".join(struct.pack("<Q", 0x7E000000 + 0x10000 * t + i) for t in range(3) for i in range(256)))
    draw = bytearray(0x98)
    struct.pack_into("<Q", draw, 0x18, TEXTURES)
    struct.pack_into("<QQ", draw, 0x48, TEXTURES + 0x800, TEXTURES + 0x1000)
    struct.pack_into("<QQQ", draw, 0x78, WORLD_VB, 0, LAYER_VB)
    w.write(WORLD_DRAW, struct.pack("<Q", w.alloc(bytes(draw))))


def lit_world(flags, start_laf=None):
    """Runs of surfaces, sharing lightmaps, probes and vertices or not, with an index buffer that may be nearly full."""
    surfaces, runs, index_at = b"", [], 0
    lafs = [rng.randrange(1 << 32) for _ in range(3)]
    laf, first, base = start_laf if start_laf is not None else rng.choice(lafs), rng.randrange(1 << 16), 0
    for _ in range(rng.choice((1, 2, 4, 9))):
        if rng.random() < 0.35:
            laf = rng.choice(lafs) ^ rng.choice((0, 0, 1 << 8, 1, 1 << 16, 1 << 24))
        if rng.random() < 0.35:
            first = rng.randrange(1 << 16)
        if rng.random() < 0.3:
            base += rng.randrange(1, 40)
        count = rng.randrange(1, 4)
        runs += [count - 1, index_at]
        for _ in range(count):
            tris = rng.randrange(1, 12)
            surfaces += struct.pack("<IIHHIQI4x", rng.randrange(1 << 20), first, rng.randrange(3, 60), tris, base, 0, laf)
            base += 3 * tris
        index_at += count
    walk = struct.pack(f"<{len(runs) + 1}H", *runs, 0x8000 | rng.randrange(0x8000))
    indices = struct.pack(f"<{base}H", *(rng.randrange(1 << 16) for _ in range(base)))
    total = rng.choice((40, 60, 90, 0x1000))
    used = rng.choice((0, 0, total // 2, total - 5, total))
    in_pool = rng.random() < 0.5
    decl, cached_ib = rng.randrange(16), rng.randrange(3)
    # what the caller left on the samplers: nothing, or one of the world's textures (perhaps the first surface's)
    probe, lightmap = rng.choice(((laf >> 8 & 0xFF, laf & 0xFF), (lafs[0] >> 8 & 0xFF, lafs[0] & 0xFF)))
    current = [rng.choice((0, texture_at(t, i))) for t, i in ((0, probe), (1, lightmap), (2, lightmap))]

    def run(w):
        bsp_world(w)
        buffers = D.make_buffers(w, 2)
        w.write(DYN, struct.pack("<iiQ", used, total, buffers[0]))
        w.write(0x14419D138, struct.pack("<iiQ", used if in_pool else 0, total if in_pool else 0x3000, buffers[1]))
        w.write(0x14419D150, struct.pack("<Q", 0x14419D138 if in_pool else DYN))
        world = bytearray(0x348)
        struct.pack_into("<Q", world, 0x118, w.alloc(indices))
        struct.pack_into("<Q", world, 0x330, w.alloc(surfaces))
        w.write(WORLD, struct.pack("<Q", w.alloc(bytes(world))))
        prim = bytearray(0x50)
        struct.pack_into("<QQi", prim, 0, D.DEVICE, (0, *buffers)[cached_ib], decl)
        w.write(PRIM, bytes(prim))
        w.write(ITER, struct.pack("<Q", w.alloc(walk)))
        w.write(STREAM, struct.pack("<QQQQI", ITER, *current, flags))
    return {"args": [STREAM, PRIM], "setup": run}


def pretess_world(tech_type, flags):
    """A list of pre-tessellated surfaces of four materials, which differ in cull flags, technique and its flags."""
    technique_flags = rng.choice((0, 0x1C, 0x1C, 0x1C, rng.randrange(0x40)))
    state_flags = rng.randrange(256)
    materials = [(state_flags ^ rng.choice((0, 0, 1, 0x40, 0xBE)), rng.choice((None, 0x1C, 0x1C, rng.randrange(0x40))))
                 for _ in range(4)]
    group = lambda: rng.randrange(4) | rng.choice((0, 0, 0x4000, 0x01230000))
    count = rng.choice((1, 2, 5, 12))
    items, drawgroup, probe, lightmap = [], group(), rng.choice((0, 7, 0xFF)), rng.choice((0, 7, 0xFF))
    first, vb, base, vertices = rng.randrange(1 << 16), WORLD_VB, rng.randrange(1000), rng.randrange(3, 1 << 16)
    for _ in range(count):
        tris = rng.randrange(1, 0x10000)
        items.append((drawgroup, lightmap, probe, tris, base, first, vb, vertices))
        base += 3 * tris
        if rng.random() < 0.3:
            drawgroup = group()
        if rng.random() < 0.3:
            probe = rng.randrange(256)
        if rng.random() < 0.3:
            lightmap = rng.randrange(256)
        if rng.random() < 0.3:
            base += rng.randrange(1, 99)
        if rng.random() < 0.3:
            first, vb, vertices = rng.randrange(1 << 16), rng.choice((WORLD_VB, LAYER_VB)), rng.randrange(3, 1 << 16)
    data = b"".join(struct.pack("<IBBHiiQi4x", *i) for i in items)
    decoded = [rng.randrange(1 << 27) for _ in range(32)]
    samplers = [rng.choice((0, texture_at(t, i))) for t, i in ((0, items[0][2]), (1, items[0][1]), (2, items[0][1]))]
    streams = rng.choice((((0, 0, 0), (0, 0, 0)), ((0x2C, items[0][6], items[0][5] * 0x2C & 0xFFFFFFFF), (0, 0, 0)),
                          ((0x2C, WORLD_VB, 0), (8, LAYER_VB, 0))))
    sorted_at = [rng.randrange(1, 4000) for _ in range(4)]

    def run(w):
        bsp_world(w)
        w.write(DECODE_SAMPLER, struct.pack("<32I", *decoded))
        for i, (flags_, other) in enumerate(materials):
            technique = w.alloc(struct.pack("<QHH4x", 0, other, 1)) if other is not None else 0
            techniques = [w.alloc(struct.pack("<QHH4x", 0, 0, 1))] * 54
            techniques[tech_type] = technique
            remapped = w.alloc(bytes(0x18) + struct.pack("<54Q", *techniques))
            material = bytearray(0x80)
            material[0x59] = flags_
            struct.pack_into("<Q", material, 0x60, w.alloc(bytes(0x10) + struct.pack("<Q", remapped)))
            w.write(MATERIAL_POOL + 0x80 * sorted_at[i], bytes(material))
            w.write(SORTED_MATERIALS + 2 * i, struct.pack("<H", sorted_at[i]))
        material = bytearray(0x80)
        material[0x59] = state_flags
        state = bytearray(0xBE0)
        struct.pack_into("<QQQ", state, 0x78, *samplers)
        struct.pack_into("<Q", state, 0x110, D.DEVICE)
        for i, (stride, vb_, offset) in enumerate(streams):
            struct.pack_into("<I4xQI", state, 0x128 + 0x18 * i, stride, vb_, offset)
        struct.pack_into("<Q", state, 0x160, w.alloc(bytes(material)))
        struct.pack_into("<Q", state, 0x170, w.alloc(struct.pack("<QHH4x", 0, technique_flags, 1)))
        struct.pack_into("<Q", state, 0x178, w.alloc(bytes(0x1B) + bytes([flags]) + bytes(12)))
        w.write(STATE, bytes(state))
        w.write(CONTEXT, struct.pack("<QQ", SOURCE, STATE))
        # something follows the end, of the same draw group and joinable: only the end pointer stops the walk
        at = w.alloc(data + struct.pack("<IBBHiiQi4x", items[-1][0], 1, 2, 3, base, first, vb, vertices))
        w.write(ITER, struct.pack("<QQ", at, at + len(data)))
    return run


CASES += [
    {"name": "R_DrawTrianglesLit", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [lit_world(flags) for flags in range(8) for _ in range(40)]
     # the first surface's lightmap and probe are the walk's starting value, so nothing is set for it
     + [lit_world(7, 0x1234FF20) for _ in range(10)]},
    {"name": "R_DrawBspDrawSurfsLitPreTess", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [ITER, CONTEXT], "setup": pretess_world(9, flags)} for flags in range(8) for _ in range(25)]},
    {"name": "R_DrawBspDrawSurfsPreTess", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [ITER, CONTEXT, tech], "setup": pretess_world(tech, 0)}
                for tech in (0, 1, 2, 3, 4, 25) for _ in range(60)]},
]
