"""What R_CreateForInitOrReset (gfx_d3d/r_init.cpp, Store 1401DE770) makes: itself, sub_1401B9600 (the random rotations
image), Image_AllocProg (1401DAD90), sub_140202C50 (the static model cache's vertices), and R_CreateParticleCloudBuffer
(1401C22D0) with its qsort comparison (1401C2BA0), against fake_d3d9's device.

R_CreateForInitOrReset runs everything rebuilt for real except the particle clouds (tested alone here); each event
query failing in turn, and the occlusion queries. The particle clouds' four buffers are compared whole, from a rand()
that gives the same sequence to both sides; qsort logs its arguments and runs the comparison it was given on the
first two particles (observed), without sorting. Its buffers failing isn't covered: the original writes through null
then (the vertex buffers' failure is fatal before that).
"""
import random
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

DVAR = D.OBJECTS + 0x1000
CLOUDS, CLOUD_SIZE = D.OBJECTS + 0x10000, 0x28000
RAND = [0]


def text(mu, va):
    return bytes(mu.mem_read(va, 64)).split(b"\0")[0].decode()


def logged(name, args=0, returns=None):
    regs = (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9)[:args]

    def fake(mu):
        D.log_line(mu, " ".join([name] + [f"{mu.reg_read(r) & 0xFFFFFFFF:#x}" for r in regs]))
        return returns
    return fake


def image_setup(mu):
    stack = mu.reg_read(X.UC_X86_REG_RSP)
    flags, fmt, name = (struct.unpack("<Q", bytes(mu.mem_read(stack + o, 8)))[0] for o in (0x28, 0x30, 0x38))
    regs = [mu.reg_read(r) for r in (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9)]
    D.log_line(mu, "Image_Setup " + " ".join(f"{r & 0xFFFFFFFF:#x}" for r in regs + [flags, fmt]) + " " + text(mu, name))


def register_bool(mu):
    D.log_line(mu, f"Dvar_RegisterBool {text(mu, mu.reg_read(X.UC_X86_REG_RCX))} {mu.reg_read(X.UC_X86_REG_RDX) & 0xFF} "
                   f"{mu.reg_read(X.UC_X86_REG_R8) & 0xFFFFFFFF:#x} {text(mu, mu.reg_read(X.UC_X86_REG_R9))}")
    return DVAR


FAKES = {"R_InitRenderTargets": logged("R_InitRenderTargets"), "R_InitRenderBuffers": logged("R_InitRenderBuffers"),
         "R_CreateParticleCloudBuffer": logged("R_CreateParticleCloudBuffer"), "Image_Setup": image_setup,
         "sub_1401B9370": logged("sub_1401B9370", 1), "sub_140203630": logged("sub_140203630", 1),
         "Dvar_RegisterBool": register_bool, "Dvar_GetBool": logged("Dvar_GetBool", 0, 0),
         "R_InitTempSkinBuf": logged("R_InitTempSkinBuf"), "R_WarnOncePerFrame": logged("R_WarnOncePerFrame", 2),
         "Sys_EnterCriticalSection": logged("enter", 1), "Sys_LeaveCriticalSection": logged("leave", 1)}


def world(minimal=0, fail=None, ssao=1, inited=0):
    def run(w):
        D.make_device(w)
        D.make_objects(w, 70, fail or {})
        D.make_buffers(w, 8)
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        w.write(DVAR, bytes(0x10) + b"\1" + bytes(0x2F))
        w.write(0x14442ECA0, struct.pack("<Q", DVAR))
        w.write(0x14442F40C, bytes([minimal]))
        w.write(0x14442F439, bytes([ssao]))
        w.write(0x144190924, bytes([inited]))
        w.write(0x14442F468, struct.pack("<I", 1))
        w.write(0x144435AF8, b"\x99" * 0x100)
        w.write(0x144435C48, b"\x99" * 9)
        w.write(0x144435BF8, b"\x99" * 4)
        w.write(0x14442F440, b"\x99" * 8)
        w.write(0x14442F130, bytes(range(1, 0xA1)) * 4)
    return run


HR = 0x8876086A  # D3DERR_NOTAVAILABLE


def rand(m, mu):
    RAND[0] = (RAND[0] * 214013 + 2531011) & 0xFFFFFFFF
    mu.reg_write(X.UC_X86_REG_RAX, RAND[0] >> 16 & 0x7FFF)


def qsort(m, mu):
    base, count, size, compare = (mu.reg_read(r) for r in (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8,
                                                           X.UC_X86_REG_R9))
    D.log_line(mu, f"qsort {base:#x} {count:#x} {size:#x}")
    mu.reg_write(X.UC_X86_REG_RDX, base + size)
    mu.reg_write(X.UC_X86_REG_RIP, compare)  # the comparison returns to qsort's caller, which ignores the result


def cloud_world(seed):
    def run(w):
        RAND[0] = seed
        D.make_device(w)
        D.make_buffers(w, 4, memory=CLOUDS, size_each=CLOUD_SIZE)
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        w.write(DVAR, bytes(0x10) + b"\1" + bytes(0x2F))
        w.write(0x14442ECA0, struct.pack("<Q", DVAR))
        w.m.mu.mem_write(CLOUDS, b"\xCD" * (4 * CLOUD_SIZE))  # OBJECTS is cleared before every call
    return run


def points():
    rng = random.Random(2)
    out = [struct.pack("<3f", *p) for p in ((0, 0, 0), (1, 0, 0), (0, -1, 0), (0.5, 0.5, 0.5), (float("nan"), 0, 0),
                                            (float("inf"), 0, 0), (1e30, 1e30, 0))]
    return out + [struct.pack("<3f", *(rng.uniform(-1, 1) for _ in range(3))) for _ in range(8)]


CASES = [
    {"name": "R_CreateForInitOrReset", "ret": "bool", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [], "setup": world(minimal, None, ssao, inited)}
                for minimal in (0, 1) for ssao in (0, 1) for inited in (0, 1)]
     + [{"args": [], "setup": world(minimal, {n: HR})} for minimal in (0, 1) for n in (0, 1, 2, 17, 32)]
     + [{"args": [], "setup": world(0, {n: HR for n in ns})} for ns in ((33,), (64,), (65,), range(33, 66))]},
    {"name": "sub_1401B9600", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [], "setup": world(ssao=ssao)} for ssao in (0, 1)]},
    {"name": "Image_AllocProg", "ret": "uint64", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [i, 3 + i, 0xF0 - i], "setup": world()} for i in range(16)]},
    {"name": "sub_140202C50", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [], "setup": world()}]},
    {"name": "sub_1401C2BA0", "ret": "int", "builds": ["iw5mp_ship"],
     "inputs": [[a, b] for a in points() for b in points()]},
    {"name": "R_CreateParticleCloudBuffer", "ret": "void", "builds": ["iw5mp_ship"], "observe": {"sub_1401C2BA0": "qq"},
     "imports": {"api-ms-win-crt-utility-l1-1-0.dll!rand": (rand, 0), "api-ms-win-crt-utility-l1-1-0.dll!qsort": (qsort, 0)},
     "inputs": [{"args": [], "setup": cloud_world(seed)} for seed in (1, 77)]},
]
