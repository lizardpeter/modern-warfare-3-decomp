"""gfx_d3d/r_draw_staticmodel.cpp: sub_1401D6FE0 (Store 1401D6FE0), a static model surface's index and vertex buffers,
and gfx_d3d/r_xsurface.cpp's XSurfaceGetVert0Size (1400F4640).

The zone lookups are the real ones (test_db_registry's g_zones); the state's prim cache is in OBJECTS and compared
with fake_d3d9's log.
"""
import random
import struct

from unicorn import x86_const as UX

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
    {"name": "XSurfaceGetNumTris", "ret": "uint", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [rng.randbytes(0x58)]} for _ in range(8)]},
    {"name": "XSurfaceGetNumVerts", "ret": "uint", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [rng.randbytes(0x58)]} for _ in range(8)]},
]


# The static model draws sub_1401D5190, sub_1401D5BC0 and sub_1401D5E90: lists of surfaces and models in scratch, the
# walk's cursor and the draw stream in OBJECTS (compared). The placement, the lighting and the pass's per-prim
# arguments are logging fakes, which show the order the draws are made in.
CONTEXT = D.OBJECTS + 0x181000
ITER = D.OBJECTS + 0x181100
STREAM = D.OBJECTS + 0x181200
SOURCE = D.OBJECTS + 0x1B0000
BACK_END = D.OBJECTS + 0x100000 - 0x41AA0  # its tail lands just below the device log


def logged(name, *regs):
    return lambda mu: D.log_line(mu, name + "".join(f" {mu.reg_read(r) & mask:#x}" for r, mask in regs))


RCX64, RCX32, RDX64 = (UX.UC_X86_REG_RCX, (1 << 64) - 1), (UX.UC_X86_REG_RCX, 0xFFFFFFFF), (UX.UC_X86_REG_RDX, (1 << 64) - 1)
FAKES = {"R_DrawStaticModel_SetPlacement": logged("placement", RCX64, RDX64),
         "R_SetModelLightingCoordsForSource": logged("lighting coords", RCX32, RDX64),
         "sub_1401EA350": logged("ground lighting", RCX64, RDX64),
         "R_SetupPassPerPrimArgs": D.log_pointed("per-prim args", 16)}


def surface(zone):
    surf = bytearray(0x58)
    struct.pack_into("<HHBxHH", surf, 2, *(rng.randrange(1, 1 << 16) for _ in range(2)), zone, rng.randrange(5000), 0)
    struct.pack_into("<Q", surf, 0x10, 0x20000000 + 0x100000 * zone + rng.randrange(1 << 12) * 2)
    struct.pack_into("<Q", surf, 0x28, 0x10000000 + 0x100000 * zone + rng.randrange(1 << 12) * 0x20)
    return bytes(surf)


def draw_world(pretess):
    surf_sets = [b"".join(surface(rng.randrange(33)) for _ in range(16)) for _ in range(2)]
    count = rng.choice((1, 2, 5))
    lists, packed = b"", []
    offsets = []
    for _ in range(3):
        offsets.append(len(lists))
        models = [rng.randrange(20) for _ in range(rng.randrange(1, 4))]
        if pretess:
            lists += struct.pack("<QHHi", rng.randrange(2), rng.randrange(1, 60), rng.choice((0, 1, 2, 0x1000, 0x1001, 0xFFFF)),
                                 rng.randrange(1 << 20))
        else:
            lists += struct.pack("<QH", rng.randrange(2), len(models)) + struct.pack(f"<{len(models)}H", *models)
            lists += bytes(-len(lists) % 4)
    packed = [rng.choice(offsets) // 4 << 4 | rng.randrange(16) for _ in range(count)]
    header = rng.randrange(1 << 12) | count - 1 << 12
    drawn = b"".join(bytes(0x42) + struct.pack("<H", rng.choice((0, 1, 1, 77, 0xFFFF))) + bytes(0x14) for _ in range(20))
    cached = rng.randrange(3)

    def run(w):
        D.make_device(w)
        zones_setup(w)
        surfs = [w.alloc(s) for s in surf_sets]
        data = bytearray(lists)
        for at in offsets:
            struct.pack_into("<Q", data, at, surfs[struct.unpack_from("<Q", data, at)[0]])
        lists_va = w.alloc(bytes(data) + bytes(16))
        positions = w.alloc(struct.pack("<HH", 0x123, header) + struct.pack(f"<{count}H", *packed))
        w.write(0x144431BB0, struct.pack("<Q", w.alloc(bytes(0x340) + struct.pack("<Q", D.OBJECTS + 0x182000))))
        w.write(D.OBJECTS + 0x182000, drawn)
        w.write(0x14419D0F0, struct.pack("<Q", 0x5CAC0000))
        w.write(BACK_END + 0x419C0, struct.pack("<Q", w.alloc(struct.pack("<iiQ", 0, 0, 0x5C1D0000))))
        w.write(BACK_END + 0x419E0, struct.pack("<Q", 0x1B7E5500))
        state = bytearray(0xBE0)
        struct.pack_into("<QQ", state, 0x110, D.DEVICE, (0, 0x1B7E5500, 0x10000000)[cached])
        w.write(STATE, bytes(state))
        w.write(SOURCE, bytes(0x1480) + struct.pack("<Q", BACK_END))
        w.write(CONTEXT, struct.pack("<QQ", SOURCE, STATE))
        # sub_1401D5BC0 reads the header itself; the others start after it
        w.write(ITER, struct.pack("<QQ", lists_va, positions))
        w.write(ITER + 0x10, struct.pack("<QQ", lists_va, positions + 4))
        w.write(STREAM, struct.pack("<QHH4xQ", ITER + 0x10, 0x123, header, lists_va) + b"\xCC" * 0x28)
    return run, header << 16 | 0x123


PRETESS = [draw_world(True) for _ in range(50)]
CASES += [
    {"name": "sub_1401D5190", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [STREAM, CONTEXT], "setup": draw_world(False)[0]} for _ in range(50)]},
    {"name": "sub_1401D5BC0", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [ITER, CONTEXT], "setup": draw_world(False)[0]} for _ in range(50)]},
    {"name": "sub_1401D5E90", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [ITER + 0x10, header, CONTEXT], "setup": setup} for setup, header in PRETESS]},
]
