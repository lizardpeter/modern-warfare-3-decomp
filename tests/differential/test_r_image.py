"""gfx_d3d/r_image.cpp's texture creators, Image_Create1DTexture_PC (Store 1401DAE20), Image_Create2DTexture_PC
(1401DAF50) and Image_CreateCubeTexture_PC (1401DB1E0), and gfx_d3d/r_rendertarget.cpp's
R_InitFullscreenRenderTargetImage (1401F5C50), against fake_d3d9's device.

Every combination of the image flags that pick usage and pool, over the depth formats and their neighbours, with the
creation succeeding or failing. Com_Error, R_ErrorDescription, the thread priority functions and
R_InitRenderTargetImage are logging fakes; Com_Error's fake returns, which shows what follows it.
"""
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

IMAGE = D.OBJECTS + 0x1000
TARGET = D.OBJECTS + 0x1100
DESCRIPTION = D.OBJECTS + 0x1200


def logged(name):
    return lambda mu: D.log_line(mu, name)


def fake_description(mu):
    D.log_line(mu, f"R_ErrorDescription {mu.reg_read(X.UC_X86_REG_RCX) & 0xFFFFFFFF:#x}")
    return DESCRIPTION


def fake_target_image(mu):
    stack = mu.reg_read(X.UC_X86_REG_RSP)
    usage = struct.unpack("<I", bytes(mu.mem_read(stack + 0x28, 4)))[0]
    target = struct.unpack("<Q", bytes(mu.mem_read(stack + 0x30, 8)))[0]
    regs = [mu.reg_read(r) for r in (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9)]
    D.log_line(mu, f"R_InitRenderTargetImage {regs[0] & 0xFFFFFFFF:#x} {regs[1] & 0xFFFF:#x} {regs[2] & 0xFFFF:#x} "
                   f"{regs[3] & 0xFFFFFFFF:#x} {usage:#x} {target:#x}")


FAKES = {"Sys_TempPriorityAtLeastNormalBegin": logged("priority begin"),
         "Sys_TempPriorityAtLeastNormalEnd": logged("priority end"),
         "R_ErrorDescription": fake_description, "R_InitRenderTargetImage": fake_target_image,
         "Com_Error": lambda mu: D.log_printf(mu, "Com_Error", 1)}


def world(result=0, mip_cubes=1, multisample=0, shared=0, scene_depth=0, sizes=(1280, 720, 1920, 1080)):
    def run(w):
        D.make_device(w)
        objects = D.make_objects(w, 4, result)
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        w.write(DESCRIPTION, b"D3DERR_X\0")
        w.write(IMAGE, bytes(range(0x20)) + struct.pack("<Q", w.alloc(b"~img-test\0")))
        w.write(0x14442F436, bytes([mip_cubes]))
        w.write(0x144432660, struct.pack("<4i", *sizes))
        w.write(0x1444326B8 + 0x28, struct.pack("<I", 0x4B))
        w.write(0x1444326B8 + 0x3550, struct.pack("<i", multisample))
        w.write(0x1444326B8 + 0x3560, struct.pack("<Q", objects[2] if shared else 0))
        w.write(0x144760E30, struct.pack("<Q", objects[3] if scene_depth else 0))
        w.write(TARGET, bytes(range(0x40, 0x60)))
    return run


FLAGS = [a | b | c | d for a in (0, 0x1000000) for b in (0, 0x2000000) for c in (0, 0x4000000) for d in (0, 0xF8FFFFFF)]
FORMATS = [0x15, 0x4A, 0x4B, 0x4C, 0x4D, 0x4E, 0x4F, 0x50, 0x51, 0x31545844]

CASES = [
    {"name": "Image_Create1DTexture_PC", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [IMAGE, 256, 1, flags, fmt], "setup": world()} for flags in FLAGS for fmt in FORMATS]
     + [{"args": [IMAGE, 0xFFFF, 0, 0, 0x15], "setup": world(0x8876086C)}]},
    {"name": "Image_Create2DTexture_PC", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [IMAGE, 256, 128, 9, flags, fmt], "setup": world()} for flags in FLAGS for fmt in FORMATS]
     + [{"args": [IMAGE, 0xFFFF, 0x8000, 0, 0, 0x15], "setup": world(0x8876086C)}]},
    {"name": "Image_CreateCubeTexture_PC", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [IMAGE, 64, mips, 0x31545844], "setup": world(result, cubes)}
                for mips in (0, 1, 7) for cubes in (0, 1) for result in (0, 0x8876086C)]},
    {"name": "R_InitFullscreenRenderTargetImage", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [2, screen, picmip, 0x15, 0, TARGET], "setup": world(sizes=sizes)}
                for screen in (0, 1, 2, 3) for picmip in (0, 1, 2, 11)
                for sizes in ((1280, 720, 1920, 1080), (1, 1, 3, 2), (70000, 65536, 65537, 131073))]
     + [{"args": [2, 0, 0, 0x15, usage, TARGET], "setup": world(result, 1, ms, shared, scene)}
        for usage in (0, 1, 2) for ms in (0, 4) for shared in (0, 1) for scene in (0, 1)
        for result in (0, 0x8876086C)]},
]
