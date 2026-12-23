"""gfx_d3d/rb_tess.cpp: the surface lists R_TessSparkSurfList (Store 1401BB370), R_TessParticleCloudList (1401BAFE0) and
R_TessTrianglesPreTessList (1401BB220), with the small functions they use: R_ChangeDepthHackNearClip (1401FE780),
R_ChangeObjectPlacementAlternate (1401FE8D0), R_ChangeObjectScaledPlacementRemote (1401FE990), sub_1401FBCE0 and
DB_GetMaterialAtIndex (14010C540).

The source and command buffer states, the walks' cursors and the frame's data are in OBJECTS (compared). The pass's
argument setters (tested in test_r_shade.py) and what isn't rebuilt yet (R_SetParticleCloudConstants,
R_ChangeObjectPlacement_Core) are logging fakes; each also logs a checksum of both states, so what was changed before
each call is compared, not only what is left at the end. Vertex declarations, the depth range, buffers and draws run
for real down to fake_d3d9's device.
"""
import random
import struct
import zlib

from unicorn import x86_const as UX

import fake_d3d9 as D
import test_r_draw_bsp as BSP

rng = random.Random(373)
STATE, SOURCE = D.OBJECTS + 0x180000, D.OBJECTS + 0x1B0000
ARGS = D.OBJECTS + 0x1E0000
ITER = D.OBJECTS + 0x1E0100
BACK_END = D.OBJECTS + 0x188000 - 0x110800  # its spark and cloud data lie between the state and the source
SPARKS, CLOUDS = BACK_END + 0x110800, BACK_END + 0x111E00
IDENTITY = 0x14418F140
CLOUD_VB, CLOUD_IB, SPARK_VB, SPARK_IB = 0xC1000001, 0xC1000002, 0xC1000003, 0xC1000004
PRETESS_IB, SPARK_MESH_VB = 0xC1000005, 0xC1000006
STATE_SIZE, SOURCE_SIZE = 0xBE0, 0x1820


def states(mu):
    return " ".join(f"{zlib.crc32(bytes(mu.mem_read(at, size))):#x}" for at, size in
                    ((STATE, STATE_SIZE), (SOURCE, SOURCE_SIZE)))


def context_fake(name):
    def fake(mu):
        context = bytes(mu.mem_read(mu.reg_read(UX.UC_X86_REG_RCX), 16)).hex()
        D.log_line(mu, f"{name} [{context}] {states(mu)}")
    return fake


def fake_core(mu):
    D.log_line(mu, f"placement {mu.reg_read(UX.UC_X86_REG_RCX):#x} {mu.reg_read(UX.UC_X86_REG_RDX):#x} "
                   f"{mu.reg_read(UX.UC_X86_REG_XMM2) & 0xFFFFFFFF:#x} {mu.reg_read(UX.UC_X86_REG_R9) & 0xFFFFFFFF:#x} "
                   + states(mu))


def fake_cloud_constants(mu):
    D.log_line(mu, f"cloud constants {mu.reg_read(UX.UC_X86_REG_RCX):#x} {mu.reg_read(UX.UC_X86_REG_RDX):#x} "
                   f"{mu.reg_read(UX.UC_X86_REG_R8) & 0xFFFFFFFF:#x} " + states(mu))


FAKES = {"R_ChangeObjectPlacement_Core": fake_core}
LIST_FAKES = {**FAKES, "R_SetParticleCloudConstants": fake_cloud_constants,
              **{n: context_fake(n) for n in ("R_SetupPassCriticalPixelShaderArgs", "R_SetupPassPerObjectArgs",
                                              "R_SetupPassPerPrimArgs")}}


def random_floats(n):
    return struct.pack(f"<{n}f", *(rng.uniform(-100, 100) for _ in range(n)))


def list_world(tech_type=0, technique_flags=0, world_format=0, streams=None, index_buffers=(0,), placements=(0, 0, 0)):
    """What every list needs: the device, the states with a pass whose vertex declaration differs per vertex type, and
    the shared draw constants."""
    source = bytearray(SOURCE_SIZE)
    source[0xE00:0xE00 + 0x540] = random_floats(0x150)
    struct.pack_into("<84H", source, 0x163C, *(rng.choice((0xFFFF, rng.randrange(1 << 16))) for _ in range(84)))
    struct.pack_into("<16H", source, 0x1754, *(rng.choice((0xFFFF, rng.randrange(1 << 16))) for _ in range(16)))
    struct.pack_into("<Q", source, 0x1480, BACK_END)
    struct.pack_into("<3Q", source, 0x1778, *placements)
    struct.pack_into("<I", source, 0x1798, rng.choice((0, 1, 2)))
    struct.pack_into("<i", source, 0x17BC, rng.choice((0, 1, 5, -1)))
    state = bytearray(STATE_SIZE)
    struct.pack_into("<QQi", state, 0x110, D.DEVICE, rng.choice(index_buffers), rng.randrange(16))
    for i, (stride, vb, offset) in enumerate(streams or ((0, 0, 0), (0, 0, 0))):
        struct.pack_into("<I4xQI", state, 0x128 + 0x18 * i, stride, vb, offset)
    struct.pack_into("<Q", state, 0x158, rng.choice((0, 0xDEC10002, 0xDEC1000E)))
    struct.pack_into("<i", state, 0x184, rng.choice((0, -1)))
    struct.pack_into("<8i", state, 0xBB8, *(rng.randrange(2000) for _ in range(8)))
    vs_cached = rng.random() < 0.5
    scale = random_floats(1)

    def run(w):
        BSP.bsp_world(w)
        w.write(IDENTITY, bytes(12) + struct.pack("<f", 1) + bytes(12) + scale)
        w.write(0x14418F168, struct.pack("<4Q", CLOUD_VB, CLOUD_IB, SPARK_VB, SPARK_IB))
        w.write(BACK_END + 0x419E0, struct.pack("<Q", PRETESS_IB))
        decl = w.alloc(bytes(0x30) + struct.pack("<16Q", *(0xDEC10000 + i for i in range(16))))
        vs = w.alloc(struct.pack("<QQ", 0, 0x5EADE200))
        pass_ = w.alloc(struct.pack("<QQQ", decl, vs, 0) + bytes([0, 0, 0, 7]) + bytes(12))
        technique_set = w.alloc(bytes(8) + bytes([world_format]) + bytes(7))
        w.write(SOURCE, bytes(source))
        struct.pack_into("<Q", state, 0x160, w.alloc(bytes(0x60) + struct.pack("<Q", technique_set) + bytes(0x18)))
        struct.pack_into("<Q", state, 0x170, w.alloc(struct.pack("<QHH4x", 0, technique_flags, 1)))
        struct.pack_into("<Q", state, 0x178, pass_)
        struct.pack_into("<Q", state, 0xBB0, vs if vs_cached else 0)
        w.write(STATE, bytes(state))
        w.write(ARGS, struct.pack("<QQQi", SOURCE, STATE, 0x1157, tech_type))
    return run


def spark_input():
    materials = [rng.randrange(1 << 16) for _ in range(2)]
    material, count = materials[0], rng.choice((1, 2, 5))
    items = []
    for _ in range(count):
        items.append((material, rng.choice((0, 63, rng.randrange(64)))))
        if rng.random() < 0.2:
            material = materials[1]
    data = b"".join(struct.pack("<HH", *i) for i in items) + struct.pack("<HH", material, 1)
    meshes = [(rng.randrange(1, 9000), rng.randrange(0x9000)) for _ in range(64)]
    vert_size = rng.choice((0x14, 0x20))
    match = (vert_size, SPARK_MESH_VB, meshes[items[0][1]][1] * vert_size)
    streams = rng.choice(((match, (0, 0, 0)), (match, (4, 5, 6)), (match, (4, 0, 0)), (match, (0, 0, 6)),
                          (match[:2] + (1,), (0, 0, 0)), ((1,) + match[1:], (0, 0, 0)), ((0, 0, 0), (0, 0, 0))))
    base = list_world(streams=streams, index_buffers=(0, SPARK_IB, CLOUD_IB), placements=(rng.choice((0, IDENTITY)), 0, 0))
    clouds = [random_floats(16) for _ in range(64)]

    def run(w):
        base(w)
        w.write(BACK_END + 0x1718, struct.pack("<QQI", SPARK_MESH_VB, 0, vert_size))
        w.write(SPARKS, b"".join(struct.pack("<i4xQi4x", tris, 0, first) + cloud
                                 for (tris, first), cloud in zip(meshes, clouds)))
        at = w.alloc(data)
        w.write(ITER, struct.pack("<QQ", at, at + 4 * count))
    return {"args": [ARGS, ITER], "setup": run}


def cloud_input(flags):
    index = rng.choice((0, 253, rng.randrange(254)))
    cloud = CLOUDS + 0x40 * index
    near = lambda i: rng.choice((0, cloud + 0x40 * i, cloud))
    vb = SPARK_VB if flags & 4 else CLOUD_VB
    streams = rng.choice((((0x14, vb, 0), (0, 0, 0)), ((0x14, CLOUD_VB, 0), (0, 0, 0)), ((0x2C, vb, 8), (1, 2, 3))))
    base = list_world(streams=streams, index_buffers=(0, SPARK_IB, CLOUD_IB), placements=(near(0), near(1), near(2)))
    clouds = random_floats(13) + struct.pack("<fII", 0, flags, rng.randrange(1 << 30)) + random_floats(32)
    surf = struct.pack("<HBB", rng.randrange(1 << 16), index, rng.randrange(256))

    def run(w):
        base(w)
        w.write(cloud, clouds)
        at = w.alloc(surf + bytes(4))
        w.write(ITER, struct.pack("<QQ", at, at + 4))
    return {"args": [ARGS, ITER], "setup": run}


def pretess_input(tech_type):
    technique_flags = rng.choice((0, 0x20, 0x3C, 0x1C))
    base = list_world(tech_type, technique_flags, rng.randrange(12), index_buffers=(0, PRETESS_IB, SPARK_IB),
                      placements=(rng.choice((0, IDENTITY)), 0, 0))
    count = rng.choice((1, 3))
    data, at_index, first = b"", 30, rng.randrange(1 << 16)
    for _ in range(count + 1):
        tris = rng.randrange(1, 500)
        data += struct.pack("<IBBHiiQi4x", 5, rng.randrange(3), rng.randrange(3), tris, at_index, first, BSP.WORLD_VB, 77)
        at_index += 3 * tris

    def run(w):
        base(w)
        at = w.alloc(data)
        w.write(ITER, struct.pack("<QQ", at, at + 0x20 * count))
    return {"args": [ARGS, ITER], "setup": run}


def source_setup(flags, previous):
    base = list_world()

    def run(w):
        base(w)
        w.write(SOURCE + 0x1798, struct.pack("<I", previous))
        w.write(CLOUDS, bytes(0x1C) + struct.pack("<f", 2.5))
    return run


def room_setup(used, total):
    def run(w):
        w.write(ITER, struct.pack("<ii", used, total))
        w.write(0x14419D150, struct.pack("<Q", ITER))
    return run


CASES = [
    {"name": "R_TessSparkSurfList", "ret": "void", "builds": ["iw5mp_ship"], "fakes": LIST_FAKES,
     "inputs": [spark_input() for _ in range(150)]},
    {"name": "R_TessParticleCloudList", "ret": "void", "builds": ["iw5mp_ship"], "fakes": LIST_FAKES,
     "inputs": [cloud_input(flags) for flags in (0, 1, 2, 3, 4, 5, 6, 7, 0xFFFFFFF8) for _ in range(20)]},
    {"name": "R_TessTrianglesPreTessList", "ret": "void", "builds": ["iw5mp_ship"], "fakes": LIST_FAKES,
     "inputs": [pretess_input(tech) for tech in (0, 1, 2, 4, 8, 9, 10) for _ in range(20)]},
    {"name": "R_ChangeDepthHackNearClip", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [SOURCE, a], "setup": source_setup(a, b)} for a in (0, 1, 0x80000000) for b in (0, 1, 0x80000000)]},
    {"name": "R_ChangeObjectPlacementAlternate", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [SOURCE, CLOUDS, i], "setup": source_setup(0, 0)} for i in range(3)]},
    {"name": "R_ChangeObjectScaledPlacementRemote", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [SOURCE, CLOUDS], "setup": source_setup(0, 0)}]},
    {"name": "sub_1401FBCE0", "ret": "bool", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [tris], "setup": room_setup(used, total)} for tris, used, total in
                ((4, 0, 12), (4, 0, 11), (4, 1, 12), (0, 5, 5), (0, 6, 5), (0xFFFF, 0, 0x7FFFFFFF), (-1, 2, 0),
                 (0x7FFFFFFF, 0, 0))]},
    {"name": "DB_GetMaterialAtIndex", "ret": "uint64", "builds": ["iw5mp_ship"],
     "inputs": [[0], [1], [4799], [0xFFFF], [0xFFFFFFFF], [0x123456789]]},
]
