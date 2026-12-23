"""gfx_d3d/r_model_lighting.cpp: RB_PatchModelLighting (Store 1401E8E20), R_InitModelLightingImage (1401E9E40) and
sub_1401B54D0, against fake_d3d9's device and a fake volume texture whose texels are compared.

Patches of one colour and of light grid colours (sub_1401B2930, a logging fake) at several model indices, with and
without r_altModelLightingUpdate, for pitches with and without padding.
"""
import random
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

DEVICE = 0x1444326C0
IMAGES = D.OBJECTS + 0x1000        # the image and its system memory copy
PATCHES = D.OBJECTS + 0x2000
TEXELS = D.OBJECTS + 0x10000


def text(mu, va):
    return bytes(mu.mem_read(va, 64)).split(b"\0")[0].decode()


def dvar_get_bool(value):
    def fake(mu):
        D.log_line(mu, f"Dvar_GetBool {text(mu, mu.reg_read(X.UC_X86_REG_RCX))}")
        return 0x5500 | value  # only AL is the bool
    return fake


def light_grid_colors(mu):
    D.log_line(mu, f"sub_1401B2930 {mu.reg_read(X.UC_X86_REG_RCX):#x} {mu.reg_read(X.UC_X86_REG_RDX):#x}")


ALT = [0]


def fake_alt(mu):
    return dvar_get_bool(ALT[0])(mu)


def image_setup(mu):
    stack = mu.reg_read(X.UC_X86_REG_RSP)
    flags, fmt, name = (struct.unpack("<Q", bytes(mu.mem_read(stack + o, 8)))[0] for o in (0x28, 0x30, 0x38))
    regs = [mu.reg_read(r) for r in (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9)]
    D.log_line(mu, "Image_Setup " + " ".join(f"{r & 0xFFFFFFFF:#x}" for r in regs + [flags, fmt]) + " " + text(mu, name))


def patch_world(alt, patches, row_pitch, slice_pitch):
    data = b"".join(struct.pack("<HBBI", index, 128, colors, color) + bytes(range(0x48))
                    for index, colors, color in patches)

    def run(w):
        ALT[0] = alt
        D.make_device(w)
        objects = D.make_objects(w, 2, locks={i: (TEXELS + 0x40000 * i, row_pitch, slice_pitch) for i in (0, 1)})
        w.write(DEVICE, struct.pack("<Q", D.DEVICE))
        for i in range(2):
            w.write(IMAGES + 0x28 * i, struct.pack("<Q", objects[i]) + bytes(0x20))
        w.write(0x144440698, struct.pack("<QQ", IMAGES, IMAGES + 0x28 if alt else 0))
        w.write(PATCHES, data)
    return run


def patch_inputs():
    rng = random.Random(5)
    out = []
    for alt in (0, 1):
        for row_pitch, slice_pitch in ((0x400, 0x4000), (0x440, 0x5000), (0x400, 0x3000)):
            rows = 4 if slice_pitch >= 0x4000 else 3
            for count in (0, 1, 2, 9):
                patches = [(rng.randrange(64 * rows), rng.choice((0, 0, 1, 7)), rng.getrandbits(32) | 1)
                           for _ in range(count)]
                out.append({"args": [PATCHES, count], "setup": patch_world(alt, patches, row_pitch, slice_pitch)})
            for index in (0, 63, 64, 64 * rows - 1):
                out.append({"args": [PATCHES, 1], "setup": patch_world(alt, [(index, 0, 0xFF804020)], row_pitch, slice_pitch)})
    # a high index (all ten row bits' effect on the box and the address) for the light grid path, which writes nothing here
    out += [{"args": [PATCHES, 1], "setup": patch_world(alt, [(0xFFFF, 2, 0)], 0x400, 0x4000)} for alt in (0, 1)]
    return out


def image_world(alt, height):
    def run(w):
        ALT[0] = alt
        D.make_device(w)
        w.write(0x144440690, struct.pack("<IIQQQ", height, 0, 1, 2, 3))
        w.write(0x14442F130, bytes(range(1, 0xA1)) * 4)
    return run


CASES = [
    {"name": "sub_1401B54D0", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [[0x400, 0x10000], [0x440, 0x100], [-16, 5]]},
    {"name": "RB_PatchModelLighting", "ret": "void", "builds": ["iw5mp_ship"],
     "fakes": {"Dvar_GetBool": fake_alt, "sub_1401B2930": light_grid_colors}, "inputs": patch_inputs()},
    {"name": "R_InitModelLightingImage", "ret": "void", "builds": ["iw5mp_ship"],
     "fakes": {"Dvar_GetBool": fake_alt, "Image_Setup": image_setup},
     "inputs": [{"args": [], "setup": image_world(alt, height)} for alt in (0, 1) for height in (128, 512)]},
]
