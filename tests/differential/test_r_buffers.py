"""gfx_d3d/r_buffers.cpp: R_AllocDynamicVertexBuffer (Store 1401C1F60), sub_1401C1FE0 (1401C1FE0) and
R_AllocStaticVertexBuffer (1401C2070), against fake_d3d9's device and buffers.

r_loadForRenderer on and off; creation succeeding or failing; the lock succeeding or failing. va,
R_ErrorDescription and Sys_DirectXFatalError are logging fakes (the real fatal error doesn't return; the fake does,
which shows what each function does after it). The out-parameter is in OBJECTS, so the buffer handed back is compared.
"""
import random
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

OUT = D.OBJECTS + 0x1000
MESSAGE = D.OBJECTS + 0x1100
DESCRIPTION = D.OBJECTS + 0x1200


def fake_va(mu):
    fmt = bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RCX), 96)).split(b"\0")[0].decode()
    D.log_line(mu, f"va {fmt!r} {mu.reg_read(X.UC_X86_REG_RDX):#x} {mu.reg_read(X.UC_X86_REG_R8):#x}")
    return MESSAGE


def fake_description(mu):
    D.log_line(mu, f"R_ErrorDescription {mu.reg_read(X.UC_X86_REG_RCX) & 0xFFFFFFFF:#x}")
    return DESCRIPTION


def fake_fatal(mu):
    D.log_line(mu, f"Sys_DirectXFatalError {mu.reg_read(X.UC_X86_REG_RCX):#x}")


FAKES = {"va": fake_va, "R_ErrorDescription": fake_description, "Sys_DirectXFatalError": fake_fatal}


def world(load, create_result, lock_result):
    def run(w):
        D.make_device(w)
        D.make_buffers(w, 2, lock_result, create_result)
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        w.write(0x14442ECA0, struct.pack("<Q", w.alloc(bytes(0x10) + bytes([load]) + bytes(0x40))))
        w.write(OUT, struct.pack("<Q", 0xBAD0BAD0))
    return run


INPUTS = [{"args": [OUT, size], "setup": world(load, create, lock)}
          for load in (0, 1) for create in (0, 0x8007000E) for lock in (0, 0x8876086C) for size in (0x10, 0x4000)]

CASES = [{"name": name, "ret": "uint64", "builds": ["iw5mp_ship"], "fakes": FAKES, "inputs": INPUTS}
         for name in ("R_AllocDynamicVertexBuffer", "sub_1401C1FE0", "R_AllocStaticVertexBuffer")]


# R_InitDynamicVertexBufferState (1401C2AA0) and R_CreateDynamicBuffers (1401C2140): the gfxBuf records are in the
# image (compared); R_InitTempSkinBuf is a logging fake.
def fake_temp_skin(mu):
    D.log_line(mu, "R_InitTempSkinBuf")


def create_world(load, create_result):
    def run(w):
        world(load, create_result, 0)(w)
        D.make_buffers(w, 8, 0, create_result)
        w.write(0x14419D0F8, bytes(0xB8))
    return run


CASES += [
    {"name": "R_InitDynamicVertexBufferState", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [OUT, size], "setup": world(load, create, 0)}
                for load in (0, 1) for create in (0, 0x8007000E) for size in (0x100000, 0x480000)]},
    {"name": "R_CreateDynamicBuffers", "ret": "void", "builds": ["iw5mp_ship"],
     "fakes": dict(FAKES, R_InitTempSkinBuf=fake_temp_skin),
     "inputs": [{"args": [], "setup": create_world(load, create)} for load in (0, 1) for create in (0, 0x8007000E)]},
]


# Load_VertexBuffer (1401C1EE0) and the releases: R_FreeStaticVertexBuffer (1401C2A50), R_DestroyDynamicBuffers
# (1401C2890), R_DestroyParticleCloudBuffer (1401C2990) and sub_140202C80 (the static model cache). Every pointer the
# releases clear is in the image or OBJECTS, there or not in turn.
BYTES = bytes(random.Random(1881).randbytes(0x240))


def load_world(load, data):
    def run(w):
        world(load, 0, 0)(w)
        w.write(DESCRIPTION + 0x100, BYTES)
    return run


GFXBUF = (0x14419D100, 0x14419D118, 0x14419D140, 0x14419D160, 0x14419D178, 0x14419D198)
CLOUDS = (0x14418F168, 0x14418F170, 0x14418F178, 0x14418F180)


def pointers_world(where, mask):
    def run(w):
        D.make_device(w)
        objects = D.make_objects(w, 8)
        for i, va in enumerate(where):
            w.write(va, struct.pack("<Q", objects[i] if mask >> i & 1 else 0))
    return run


WORLD, INSTS = D.OBJECTS + 0x3000, D.OBJECTS + 0x4000


def cache_world(cache, has_world, count, vb):
    def run(w):
        pointers_world((0x14419D0F0,), vb)(w)
        w.write(0x1448614A0, struct.pack("<Q", 0x1448614A0 if cache else 0))
        w.write(0x144431BB0, struct.pack("<Q", WORLD if has_world else 0))
        w.write(WORLD + 0x2B8, struct.pack("<I", count))
        w.write(WORLD + 0x340, struct.pack("<Q", INSTS))
        w.write(INSTS, BYTES)
    return run


CASES += [
    {"name": "Load_VertexBuffer", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [OUT, DESCRIPTION + 0x100 if data else 0, size], "setup": load_world(load, data)}
                for load in (0, 1) for data in (0, 1) for size in (0, 1, 0x240)]},
    {"name": "R_FreeStaticVertexBuffer", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [D.OBJECTS_AT + 0x40], "setup": pointers_world((), 0)}]},
    {"name": "R_DestroyDynamicBuffers", "ret": "void", "builds": ["iw5mp_ship"],
     "fakes": {"sub_1401E8DE0": D.logged("sub_1401E8DE0"), "R_ShutdownTempSkinBuf": D.logged("R_ShutdownTempSkinBuf")},
     "inputs": [{"args": [], "setup": pointers_world(GFXBUF, mask)} for mask in range(64)]},
    {"name": "R_DestroyParticleCloudBuffer", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [], "setup": pointers_world(CLOUDS, mask)} for mask in range(16)]},
    {"name": "sub_140202C80", "ret": "void", "builds": ["iw5mp_ship"],
     "fakes": {"sub_140203630": D.logged("sub_140203630", "i")},
     "inputs": [{"args": [77], "setup": cache_world(c, h, n, v)} for c in (0, 1) for h in (0, 1) for n in (0, 1, 6)
                for v in (0, 1)]},
]
