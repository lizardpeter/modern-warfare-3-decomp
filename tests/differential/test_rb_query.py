"""gfx_d3d/rb_query.cpp: RB_InitOcclusionQueries (Store 1401B7720), RB_AllocOcclusionQuery (1401B71C0) and
RB_AllocSunSpriteQueries (1401B84E0).

The slots start from noise, with any number of them taken; every slot and flag is in the image and compared. The
critical section calls and R_WarnOncePerFrame are logging fakes.
"""
import random
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

SLOTS, INITED, SUN, VIEWS = 0x1441905A0, 0x144190924, 0x144190968, 0x14442F468
POSITION = D.OBJECTS + 0x1000


def logged(name, args):
    regs = (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX)[:args]
    return lambda mu: D.log_line(mu, " ".join([name] + [f"{mu.reg_read(r) & 0xFFFFFFFF:#x}" for r in regs]))


FAKES = {"Sys_EnterCriticalSection": logged("enter", 1), "Sys_LeaveCriticalSection": logged("leave", 1),
         "R_WarnOncePerFrame": logged("warn", 2)}


def world(taken=(), inited=0, views=1, seed=1):
    slots = bytearray(random.Random(seed).randbytes(16 * 0x38))
    for i in range(16):
        slots[0x38 * i] = i in taken

    def run(w):
        D.make_device(w)
        w.write(SLOTS, bytes(slots))
        w.write(INITED, bytes([inited]))
        w.write(SUN, b"\x77" * (0x1C * 5))
        w.write(VIEWS, struct.pack("<I", views))
        w.write(POSITION, struct.pack("<3f", 1.5, -200.25, 3e7))
    return run


TAKEN = [(), (0,), (1, 2), tuple(range(15)), tuple(i for i in range(16) if i != 6), tuple(range(16))]

CASES = [
    {"name": "RB_InitOcclusionQueries", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [], "setup": world((3,), inited)} for inited in (0, 1)]},
    {"name": "RB_AllocOcclusionQuery", "ret": "ushort", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [client, position, flag, ("f", bias)], "setup": world(taken, 1)}
                for taken in TAKEN for client, bias in ((0, 0.0), (3, -0.125)) for position in (0, POSITION)
                for flag in (0, 1)]},
    {"name": "RB_AllocSunSpriteQueries", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [], "setup": world(taken, 1, views)} for taken in TAKEN for views in (0, 1, 4)]},
]


# RB_DrawOcclusionQueries (1401B7430) and RB_FreeOcclusionQueries (1401B7620). Each slot draws its enabled, position,
# error and issued flags, its client and whether it has its queries; the query objects answer GetData from RESULTS: a
# result (S_OK, S_FALSE, a failure) and a sample count per object. The billboard adds to the batch as the original's
# (RB_EndTessSurface empties it).
RESULTS = D.OBJECTS + 0x5000
MAX_SAMPLES, FRAME, VERTS = 0x144435C10, 0x14442F454, 0x14418F0CC


def query_data(mu):
    index = struct.unpack("<I", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RCX) + 8, 4)))[0]
    result, samples = struct.unpack("<II", bytes(mu.mem_read(RESULTS + 8 * index, 8)))
    if result == 0:
        D.STATE["machine"].program_write(mu.reg_read(X.UC_X86_REG_RDX), struct.pack("<I", samples))
    return result


def set_verts(count):
    return lambda mu: D.STATE["machine"].program_write(VERTS, struct.pack("<i", count))


DRAW_FAKES = {"RB_SetIdentity": D.logged("RB_SetIdentity"),
              "RB_SetTessTechnique": D.logged("RB_SetTessTechnique", "qii"),
              "RB_TessRectBillboard": D.logged("RB_TessRectBillboard", "qbffif", set_verts(4)),
              "RB_EndTessSurface": D.logged("RB_EndTessSurface", "", set_verts(0)),
              "sub_1401B7E50": D.logged("sub_1401B7E50", "q", set_verts(4)),
              "R_WarnOncePerFrame": D.logged("R_WarnOncePerFrame", "iii"),
              "Sys_EnterCriticalSection": logged("enter", 1), "Sys_LeaveCriticalSection": logged("leave", 1)}


def draw_world(seed, max_samples, frame, verts=0):
    rng = random.Random(seed)
    slots, results = b"", b""
    for i in range(16):
        issued = [rng.randrange(4) != 0 for _ in range(2)]
        queries = [D.OBJECTS_AT + 0x40 * (2 * i + j) if rng.randrange(6) else 0 for j in range(2)]
        slots += struct.pack("<4B5fii2B6x2Q", rng.randrange(5) != 0, rng.randrange(3) == 0, rng.randrange(2),
                             rng.randrange(4) != 0, *(rng.uniform(-9e3, 9e3) for _ in range(3)), rng.uniform(-1, 1),
                             0.75, rng.randrange(2), 99, *issued, *queries)
        for j in range(2):
            results += struct.pack("<II", rng.choice((0, 0, 0, 1, 0x88760868)),
                                   rng.choice((0, 1, 200, 255, 256, 257, 0x80000001, 0xFFFFFFFF)))

    def run(w):
        D.make_device(w)
        D.make_objects(w, 32)
        # an IDirect3DQuery9's Issue and GetData are in slots 6 and 7
        w.m.on_import("IDirect3DObject9#6", D._logger(w.m, "Issue", 1, None))
        w.m.on_import("IDirect3DObject9#7", D._logger(w.m, "GetData", 3, query_data))
        w.write(SLOTS, slots)
        w.write(RESULTS, results)
        w.write(MAX_SAMPLES, struct.pack("<I", max_samples))
        w.write(FRAME, struct.pack("<i", frame))
        w.write(VERTS, struct.pack("<i", verts))
        w.write(0x144431AE8, struct.pack("<Q", 0xC0DE))
    return run


CASES += [
    {"name": "RB_DrawOcclusionQueries", "ret": "void", "builds": ["iw5mp_ship"], "fakes": DRAW_FAKES,
     "inputs": [{"args": [client], "setup": draw_world(seed, *w)} for seed in range(12) for client in (0, 1)
                for w in ((256, 0), (256, 7), (200, -2), (0, 1), (0xFFFFFFFF, 2), (256, 1, 4))]},
    {"name": "RB_FreeOcclusionQueries", "ret": "void", "builds": ["iw5mp_ship"], "fakes": DRAW_FAKES,
     "inputs": [{"args": [], "setup": draw_world(seed, 256, 0)} for seed in range(4)]},
]
