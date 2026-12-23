"""gfx_d3d/r_image.cpp's texture creators, Image_Create1DTexture_PC (Store 1401DAE20), Image_Create2DTexture_PC
(1401DAF50) and Image_CreateCubeTexture_PC (1401DB1E0), and gfx_d3d/r_rendertarget.cpp's
R_InitFullscreenRenderTargetImage (1401F5C50), against fake_d3d9's device.

Every combination of the image flags that pick usage and pool, over the depth formats and their neighbours, with the
creation succeeding or failing. Com_Error, R_ErrorDescription, the thread priority functions and
R_InitRenderTargetImage are logging fakes; Com_Error's fake returns, which shows what follows it.
"""
import random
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


# Load_Texture (1401DB500), Image_CountMipmaps (1401DC070) and Image_SourceBytesPerSlice (1401DC0A0). The image and
# its load definition are in OBJECTS; the upload, the file read and the external data count are logging fakes.
LOAD_DEF = D.OBJECTS + 0x2000


def fake_upload(mu):
    regs = [mu.reg_read(r) for r in (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9)]
    source = struct.unpack("<Q", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RSP) + 0x28, 8)))[0]
    D.log_line(mu, f"Image_UploadData {regs[0]:#x} " + " ".join(f"{r & 0xFFFFFFFF:#x}" for r in regs[1:]) + f" {source:#x}")


def fake_load_file(mu):
    size = struct.unpack("<2i", bytes(mu.mem_read(IMAGE + 0x10, 8)))
    D.log_line(mu, f"Image_LoadFromFile {mu.reg_read(X.UC_X86_REG_RCX):#x} {size}")
    return mu.mem_read(LOAD_DEF + 0x200, 1)[0]


LOAD_FAKES = dict(FAKES, Image_UploadData=fake_upload, Image_LoadFromFile=fake_load_file,
                  Image_CubemapFace=lambda mu: mu.reg_read(X.UC_X86_REG_RCX) & 0xFFFFFFFF ^ 0x40,
                  DB_LoadedExternalData=lambda mu: D.log_line(
                      mu, f"DB_LoadedExternalData {mu.reg_read(X.UC_X86_REG_RCX) & 0xFFFFFFFF:#x}"))


def load_world(size, map_type=3, category=3, flags=0, load_flags=0, levels=1, fmt=0x31545844, pixels=1, load=1,
               picmip=0, result=0, mip_cubes=1, file_loads=1):
    def run(w):
        world(result, mip_cubes)(w)
        w.write(LOAD_DEF + 0x200, bytes([file_loads]))
        w.write(0x14442ECA0, struct.pack("<Q", w.alloc(bytes(0x10) + bytes([load]) + bytes(0x40))))
        w.write(0x14442EC00, struct.pack("<Q", w.alloc(bytes(0x10) + struct.pack("<i", picmip) + bytes(0x40))))
        w.write(IMAGE, struct.pack("<QBBBBIii3HxxQ", 0xDEAD, map_type, 0, category, flags, 0, 0x5000, 0x6000, *size,
                                   w.alloc(b"~img-test\0")))
        w.write(LOAD_DEF, struct.pack("<B3xiii", levels, load_flags, fmt, pixels) + bytes(16))
        w.write(LOAD_DEF + 0x100, struct.pack("<Q", LOAD_DEF))
    return run


SIZES = [(1, 1, 1), (4, 4, 1), (256, 128, 1), (5, 300, 1), (2048, 2048, 1), (32, 16, 8), (1, 2, 64)]
FMTS = [0x15, 0x16, 0x1C, 0x32, 0x33, 0x4B, 0x50, 0x70, 0x72, 0x74, 0x31545844, 0x33545844, 0x35545844, 0x32545844, 0x17]
LOADS = [load_world(s, map_type=t, load_flags=f) for s in SIZES for t in (3, 4, 5, 2) for f in (0, 2)]
LOADS += [load_world((64, 32, 4), map_type=t, fmt=f, flags=7) for t in (3, 4, 5) for f in FMTS]
LOADS += [load_world((64, 32, 4), map_type=t, result=0x8876086C, mip_cubes=c, levels=7) for t in (3, 4, 5) for c in (0, 1)]
LOADS += [load_world((64, 32, 1), load=0, pixels=p) for p in (0, 1)]
LOADS += [load_world(s, category=5, pixels=0, picmip=p, flags=f, fmt=0x15) for s in SIZES for p in (0, 1, 3)
          for f in (0, 5)]
LOADS += [load_world((64, 32, 1), pixels=0, flags=f, file_loads=ok) for f in (0, 1, 4, 5) for ok in (0, 1)]

CASES += [
    {"name": "Load_Texture", "ret": "void", "builds": ["iw5mp_ship"], "fakes": LOAD_FAKES,
     "inputs": [{"args": [LOAD_DEF + 0x100, IMAGE], "setup": s} for s in LOADS]},
    {"name": "Image_CountMipmaps", "ret": "int", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [f, w, h, d]} for f in (0, 1, 2, 3) for w in (0, 1, 2, 3, 255, 256, 257, 65535)
                for h in (1, 64, 4096) for d in (1, 9, 5000)]},
    {"name": "Image_SourceBytesPerSlice", "ret": "uint", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [f, *s]} for f in FMTS + [0, 0x14, 0x75, 0x76, 0x31545845, 0x34545844, -1]
                for s in SIZES + [(3, 5, 1), (0, 0, 0), (0xFFFF, 0xFFFF, 0xFFFF)]]},
]


# The uploads: Image_UploadData (1401DC7F0) with the real copies, and the copies alone. LockRect and LockBox give the
# test's pitches (tight or padded) and compared memory; the source is random bytes.
rng = random.Random(957)
PIXELS = D.BUFFER_MEMORY
BYTES = {0x15: 4, 0x16: 4, 0x72: 4, 0x4B: 4, 0x1C: 1, 0x32: 1, 0x33: 2, 0x50: 2, 0x74: 16}
BLOCKS = {0x31545844: 8, 0x33545844: 16, 0x35545844: 16}


def stride(fmt, width):
    return (width + 3) // 4 * BLOCKS[fmt] if fmt in BLOCKS else width * BYTES.get(fmt, 4)


def upload_world(map_type, size, fmt, mip, padding, mip_cubes=1):
    source = rng.randbytes(0x9000)
    width, height = (max(v >> mip, 1) for v in size[:2])
    pitch = stride(fmt, width) + padding
    locked = struct.pack("<iiQ", pitch, pitch * height + 2 * padding, PIXELS) if map_type == 4 else struct.pack("<i4xQ", pitch, PIXELS)

    def run(w):
        world(0, mip_cubes)(w)
        texture = D.make_objects(w, 1)[0]
        w.write(IMAGE, struct.pack("<QB15x3H", texture, map_type, *size))
        w.write(D.OBJECTS + 0x3000, source)
        out = {3: 1, 4: 1}.get(map_type, 2)  # the locked rectangle's argument

        def lock(mu):
            args = [D._arg(mu, i) for i in range(5 if out == 2 else 4)]
            mu.mem_write(args[out], locked)
            args[out] = 0xDEAD
            D.log_line(mu, "lock " + " ".join(f"{a & 0xFFFFFFFF:#x}" for a in args))
            mu.reg_write(X.UC_X86_REG_RAX, 0)

        def unlock(mu):
            D.log_line(mu, "unlock " + " ".join(f"{D._arg(mu, i) & 0xFFFFFFFF:#x}" for i in range(out)))
            mu.reg_write(X.UC_X86_REG_RAX, 0)
        w.m.on_import("IDirect3DObject9#19", lock)
        w.m.on_import("IDirect3DObject9#20", unlock)
    return run


UPLOADS = [(t, s, f, mip, pad) for f in FMTS for t in (3, 4, 5, 2) for s in ((16, 8, 4), (5, 7, 3)) for mip in (0, 1, 3)
           for pad in (0, 12)]
SRC = D.OBJECTS + 0x3000
CASES += [
    {"name": "Image_UploadData", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [IMAGE, f, 4 if t == 5 else 0, mip, SRC], "setup": upload_world(t, s, f, mip, pad)}
                for t, s, f, mip, pad in UPLOADS]
     + [{"args": [IMAGE, 0x15, 2, mip, SRC], "setup": upload_world(t, (8, 8, 1), 0x15, mip, 0, 0)}
        for t in (3, 5) for mip in (0, 1, 32, 33)]},
    {"name": "Image_Upload3D_CopyData_PC", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [IMAGE, f, mip, SRC], "setup": upload_world(4, s, f, mip, pad)}
                for t, s, f, mip, pad in UPLOADS if t == 4]},
    {"name": "Image_Upload2D_CopyDataBlock_PC", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [w, h, SRC, f, stride(f, w) + pad, PIXELS], "setup": upload_world(3, (8, 8, 1), 0x15, 0, 0)}
                for f in FMTS for w, h in ((1, 1), (8, 8), (13, 6)) for pad in (0, 4)]},
]

# Making images: Image_Create3DTexture_PC (1401DB090), Image_TrackTexture (1401DC2F0), Image_Setup (1401DC1E0),
# Image_SetupRenderTarget (1401DB400), Image_AllocProg (1401DAD90) and R_InitRenderTargetImage (1401F5D90), all real
# down to the device.
SETUP_FAKES = {k: v for k, v in FAKES.items() if k != "R_InitRenderTargetImage"}


def setup_world(load=1, picmip=(0, 0), result=0, mip_cubes=1):
    def run(w):
        world(result, mip_cubes)(w)
        w.write(0x14442ECA0, struct.pack("<Q", w.alloc(bytes(0x10) + bytes([load]) + bytes(0x40))))
        w.write(IMAGE + 0xB, bytes([0xA5, *picmip]))
        for i in range(16):
            w.write(0x14442F130 + 0x28 * i, bytes(range(0x28)))
    return run


TYPES = (0, 0x10000, 0x20000, 0x30000)
CASES += [
    {"name": "Image_Create3DTexture_PC", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [IMAGE, 32, 16, 8, 1, flags, fmt], "setup": world()} for flags in FLAGS for fmt in FORMATS]
     + [{"args": [IMAGE, 0xFFFF, 0x8000, 3, 0, 0, 0x15], "setup": world(0x8876086C)}]},
    {"name": "Image_TrackTexture", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [IMAGE, t | f, fmt, *s], "setup": setup_world(picmip=p)} for t in TYPES for f in range(4)
                for fmt in (0x15, 0x31545844, 0x74) for s in SIZES for p in ((0, 0), (1, 3))]},
    {"name": "Image_Setup", "ret": "void", "builds": ["iw5mp_ship"], "fakes": SETUP_FAKES,
     "inputs": [{"args": [IMAGE, *s, t | f, 0x15, 0], "setup": setup_world(load=load)} for t in TYPES
                for f in (0, 1, 2, 3, 0x2000003, 0x10000000) for s in ((64, 32, 1), (16, 16, 8)) for load in (0, 1)]},
    {"name": "Image_SetupRenderTarget", "ret": "void", "builds": ["iw5mp_ship"], "fakes": SETUP_FAKES,
     "inputs": [{"args": [IMAGE, 1280, 720, fmt, 0], "setup": setup_world()} for fmt in FORMATS]},
    {"name": "Image_AllocProg", "ret": "uint64", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [i, 6, i & 3], "setup": setup_world()} for i in range(16)]},
    {"name": "R_InitRenderTargetImage", "ret": "void", "builds": ["iw5mp_ship"], "fakes": SETUP_FAKES,
     "inputs": [{"args": [i, 1280 >> i, 720 >> i, fmt, usage, 0x144760E00 + 0x20 * i], "setup": setup_world()}
                for i in range(15) for usage in (0, 1, 2) for fmt in (0x15, 0x4B)]},
]
