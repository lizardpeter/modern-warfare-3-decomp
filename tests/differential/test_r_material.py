"""gfx_d3d/r_material.cpp: Load_CreateMaterialPixelShader (Store 1401E6210), Load_CreateMaterialVertexShader
(1401E6320) and their per-asset forms sub_1401E6AC0 and sub_1401E6BE0, against fake_d3d9's device.

A shader without bytecode, for another renderer, or without r_loadForRenderer isn't created; a "_displace" vertex
shader needs float vertex textures. The harness's rdtsc steps 0x400 ticks a read, so the tick length decides whether
the 10 ms yield happens. The thread priority functions and Sleep are logged; the shaders are in OBJECTS (compared).
"""
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

LOAD_DEF = D.OBJECTS + 0x1000
SHADER = D.OBJECTS + 0x1100


def logged(name):
    return lambda mu: D.log_line(mu, name)


FAKES = {"Sys_TempPriorityAtLeastNormalBegin": logged("priority begin"),
         "Sys_TempPriorityAtLeastNormalEnd": logged("priority end")}


def world(program=0x5EED0000, load=1, renderer=1, shader_renderer=1, name=b"wc_l_sm", vertex_float=1, spent=0,
          msec_per_tick=1e-6, result=0):
    def run(w):
        D.make_device(w)
        D.make_objects(w, 2, result)
        w.m.on_import("kernel32.dll!Sleep", lambda mu: D.log_line(mu, f"Sleep {mu.reg_read(X.UC_X86_REG_RCX):#x}"))
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        w.write(0x14442ECA0, struct.pack("<Q", w.alloc(bytes(0x10) + bytes([load]) + bytes(0x40))))
        w.write(0x14442EB60, struct.pack("<Q", w.alloc(bytes(0x10) + struct.pack("<i", renderer) + bytes(0x40))))
        w.write(0x14442F438, bytes([vertex_float]))
        w.write(0x1444361B0, struct.pack("<Q", spent))
        w.write(0x148A37E30, struct.pack("<d", msec_per_tick))
        load_def = struct.pack("<QHH4x", program, 0x40, shader_renderer)
        w.write(LOAD_DEF, load_def)
        w.write(SHADER, struct.pack("<QQ", w.alloc(name + b"\0"), 0xBADBAD) + load_def)
    return run


WORLDS = [world(), world(program=0), world(load=0), world(renderer=0), world(shader_renderer=0x101),
          world(result=0x8876086C)]
WORLDS += [world(name=n, vertex_float=v) for n in (b"_displace", b"wc_displace_sm", b"_displac", b"") for v in (0, 1)]
# spent ticks around the 10 ms limit (0x400 more are added), and past 2^63, where the conversion is unsigned
WORLDS += [world(spent=s, msec_per_tick=t) for s, t in ((0, 10.0 / 0x400), (0, 10.1 / 0x400), (0x100000, 1e-3),
                                                        (0x2300, 1e-3), (0x2400, 1e-3), ((1 << 63) + 1, 1e-19),
                                                        ((1 << 63) + 1, 1e-6), ((1 << 64) - 0x200, 1.0))]

CASES = [{"name": name, "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
          "inputs": [{"args": args, "setup": setup} for setup in WORLDS]}
         for name, args in (("Load_CreateMaterialPixelShader", [LOAD_DEF, SHADER]),
                            ("Load_CreateMaterialVertexShader", [LOAD_DEF, SHADER]),
                            ("sub_1401E6AC0", [SHADER]), ("sub_1401E6BE0", [SHADER]))]


# The releases before a device reset (1401E6910, 1401E6960, 1401E69B0, 1401E6A10): the shader's object, or a vertex
# declaration's 16 in every pattern of a few.
def release_world(offset, mask):
    def run(w):
        D.make_device(w)
        objects = D.make_objects(w, 16)
        w.write(SHADER, bytes(range(0xB0)))
        w.write(SHADER + offset, struct.pack("<16Q" if offset == 0x30 else "<Q",
                                             *(o if mask >> i & 1 else 0 for i, o in
                                               enumerate(objects if offset == 0x30 else objects[:1]))))
    return run


CASES += [{"name": name, "ret": "void", "builds": ["iw5mp_ship"],
           "inputs": [{"args": [SHADER], "setup": release_world(offset, mask)} for mask in masks]}
          for name, offset, masks in (("sub_1401E6910", 8, (0, 1)), ("sub_1401E6960", 8, (0, 1)),
                                      ("sub_1401E69B0", 0x30, (0, 1, 0x8000, 0xA5C3, 0xFFFF)),
                                      ("sub_1401E6A10", 0x30, (0, 1, 0x8000, 0xA5C3, 0xFFFF)))]
