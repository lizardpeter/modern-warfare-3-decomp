"""gfx_d3d/r_rendercmds.cpp: R_ShutdownRenderBuffers (Store 1401F52B0) and gfx_d3d/r_cinematic.cpp:
R_Cinematic_EndLostDevice (1401C3980).

The 20 meshes have their indices and vertex buffers or not, drawn at random; everything they are in is the exe's own
memory, compared. The movie's four planes lock (each with its own row length) or fail; what is written is compared with
its surroundings.
"""
import random
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

MESHES = [0x144440C00 + 0x18AD80 * i + 0x1640 + 0x30 * j for i in range(2) for j in range(5)]
MESHES += [0x1444361F0 + 0x40 * i for i in range(4)] + [0x1444362E0 + 0x30 * i for i in range(4)]
MESHES += [0x1444363A0 + 0x30 * i for i in range(2)]


def buffers_world(seed, chance):
    choose = random.Random(seed)
    there = [(choose.random() < chance, choose.random() < chance) for _ in MESHES]

    def run(w):
        D.make_device(w)
        objects = D.make_objects(w, len(MESHES))
        for i, (at, (indices, vb)) in enumerate(zip(MESHES, there)):
            w.write(at, struct.pack("<IIQiiQQII", 1, 2, 0x5000 + i if indices else 0, 3, 4, objects[i] if vb else 0, 5, 6, 7))
        for i in range(2):
            w.write(0x144440C00 + 0x18AD80 * i + 0x419C0, b"\x99" * 0x28)
        w.write(0x144435C80, struct.pack("<Q", 0x1234))
    return run


PLANES, PIXELS = (0x1443DD878, 0x1443DD880, 0x1443DD888, 0x1443DD890), D.OBJECTS + 0x20000


def movie_world(playing, alpha, failing, heights=(48, 24)):
    def run(w):
        D.make_device(w)
        objects = D.make_objects(w, 4)

        def lock(mu):
            index = struct.unpack("<I", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RCX) + 8, 4)))[0]
            if failing >> index & 1:
                return 0x8876086C
            D.STATE["machine"].program_write(D._arg(mu, 1), struct.pack("<iiQ", 64 + 32 * index, 0, PIXELS + 0x4000 * index))
            return 0

        def logged_lock(mu):
            D.log_line(mu, f"{mu.reg_read(X.UC_X86_REG_RCX):#x}.LockRect {D._arg(mu, 0) & 0xFFFFFFFF:#x} "
                           f"{D._arg(mu, 2):#x} {D._arg(mu, 3) & 0xFFFFFFFF:#x}")
            mu.reg_write(X.UC_X86_REG_RAX, lock(mu))
        w.m.on_import("IDirect3DObject9#19", logged_lock)  # IDirect3DTexture9's LockRect and UnlockRect
        w.m.on_import("IDirect3DObject9#20", D._logger(w.m, "UnlockRect", 1, None))
        w.write(0x1443DD728, struct.pack("<Q", 0xB1 if playing else 0))
        w.write(0x1443DD798, struct.pack("<iii", heights[0], 0, heights[1]))
        w.write(PLANES[0], struct.pack("<4Q", *objects[:3], objects[3] if alpha else 0))
        w.write(0x1443DD8AC, struct.pack("<3i", 1, 2, 5))
        w.write(PIXELS, b"\x3C" * 0x10000)
    return run


CASES = [
    {"name": "R_ShutdownRenderBuffers", "ret": "void", "builds": ["iw5mp_ship"],
     "fakes": {"sub_14030D600": D.logged("sub_14030D600", "q"), "sub_1401C2B80": D.logged("sub_1401C2B80", "q")},
     "inputs": [{"args": [], "setup": buffers_world(s, c)} for s, c in ((0, 0), (1, 2), (2, 0.5), (3, 0.5), (4, 0.8))]},
    {"name": "R_Cinematic_EndLostDevice", "ret": "void", "builds": ["iw5mp_ship"],
     "fakes": {"Sys_EnterCriticalSection": D.logged("enter", "i"), "Sys_LeaveCriticalSection": D.logged("leave", "i"),
               "R_Cinematic_InitBinkTextures": D.logged("R_Cinematic_InitBinkTextures")},
     "inputs": [{"args": [], "setup": movie_world(p, a, f)} for p in (0, 1) for a in (0, 1) for f in (0, 1, 2, 4, 8, 15)]
     + [{"args": [], "setup": movie_world(1, 1, 0, (0, 1))}]},
]
