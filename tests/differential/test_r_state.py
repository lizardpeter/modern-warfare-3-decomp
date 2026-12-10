"""gfx_d3d/r_state.cpp: R_HW_SetFrontStencilOp (Store 140200090), R_HW_SetBackStencilOp (1401FFEC0), sub_140200340
(the device's render states from a material's two state words), R_HW_SetSamplerState (140200110),
R_HW_ForceSamplerState (1402018B0), R_HW_SetBlend (1401FFF40), R_ForceSetPolygonOffset (1401FF6E0), R_ChangeState_0
(1401FE9A0), R_ChangeState_1 (1401FEBE0), R_SetSampler (140200AC0) and R_SetSamplerState
(140200BD0). The command buffer state is at STATE in OBJECTS, so its cached state
words and alpha ref are compared too.

The device is fake_d3d9's: every call it gets is logged with its arguments and compared. R_ForceSetPolygonOffset is a
logged fake (its dvars and the slope-scale flag are its own test's business). Inputs: every stencil op triple, and for
the state words every field at its edges (blend off and on, each blend factor and op, cull, fill, sRGB, depth test,
one- and two-sided stencil with each op and function) plus random words.
"""
import random
import struct

import fake_d3d9 as D

rng = random.Random(9131)


def setup(w):
    D.make_device(w)


def stencil_inputs():
    return [{"args": [D.DEVICE, a, b, c], "setup": setup} for a in range(8) for b in (0, 3, 7) for c in (0, 5, 7)]


def bits_case(b0, b1):
    return {"args": [D.DEVICE, (b0 & 0xFFFFFFFF).to_bytes(4, "little") + (b1 & 0xFFFFFFFF).to_bytes(4, "little")],
            "setup": setup}


def state_inputs():
    out = [bits_case(0, 0), bits_case(0xFFFFFFFF, 0xFFFFFFFF)]
    for blend in range(1, 8):
        out.append(bits_case(blend << 8 | rng.randrange(1 << 8) | rng.randrange(16) << 16 | rng.randrange(16) << 20
                             | rng.randrange(6) << 24, 0))
    for shift, width in ((0, 4), (4, 4), (11, 1), (14, 2), (27, 1), (28, 1), (30, 1), (31, 1)):
        for v in range(1 << width):
            out.append(bits_case(0x300 | v << shift, 0))
    for v in range(1 << 8):
        out.append(bits_case(0, v))
    for two_sided in (0, 0x80):
        for _ in range(40):
            out.append(bits_case(rng.randrange(1 << 32), (rng.randrange(1 << 32) & ~0x80) | two_sided))
    return out


MIP_BIAS = 0x144435C7C  # dx.mipBias


def setup_bias(w):
    D.make_device(w)
    w.write(MIP_BIAS, (0xBF000000).to_bytes(4, "little"))  # -0.5


def sampler_inputs():
    out = [{"args": [D.DEVICE, 3, 0, 0], "setup": setup}]
    fields = (0xFF, 0xF00, 0xF000, 0xF0000, 0x300000, 0xC00000, 0x3000000, 0x4000000)
    for f in fields:
        for new, old in ((f, 0), (0, f), (f & 0x01010101 | f & 0x4000000, f)):
            out.append({"args": [D.DEVICE, 5, new, old], "setup": setup})
    for aniso_new, aniso_old in ((0, 8), (1, 8), (2, 8), (16, 1), (1, 0)):
        out.append({"args": [D.DEVICE, 1, aniso_new | 0x1200, aniso_old], "setup": setup})
    out += [{"args": [D.DEVICE, rng.randrange(16), rng.randrange(1 << 32), rng.randrange(1 << 32)], "setup": setup}
            for _ in range(120)]
    return out


def force_inputs():
    out = [{"args": [D.DEVICE, s, v], "setup": setup_bias} for s in (0, 15) for v in (0, 1, 2, 0xFFFFFFFF)]
    return out + [{"args": [D.DEVICE, rng.randrange(16), rng.randrange(1 << 32)], "setup": setup_bias}
                  for _ in range(60)]


def blend_inputs():
    out = []
    for enabled in (0, 1):
        for changed in (0, 0x700, 0xF, 0xF0, 0x7000000, 0xF0000, 0xF00000, 0xFFFFFFFF):
            out.append({"args": [D.DEVICE, enabled, changed, rng.randrange(1 << 32) & 0xF5FF5FF | 0x100],
                        "setup": setup})
    return out + [{"args": [D.DEVICE, rng.randrange(2), rng.randrange(1 << 32),
                            rng.randrange(1 << 32) & ~0x800 & ~0x8000000 & ~0x6000 & ~0x60000000 | 0x0],
                   "setup": setup} for _ in range(60)]


STATE = D.OBJECTS + 0x180000
DVARS = {"r_polygonOffsetScale": 0x14442EBC8, "r_polygonOffsetBias": 0x14442EBD0, "r_polygonOffsetBiasMult": 0x14442EBD8}
SLOPE_SCALE = 0x14442F435


def dvar_setup(values, slope):
    def run(w):
        D.make_device(w)
        for (name, va), value in zip(DVARS.items(), values):
            dvar = w.alloc(bytes(0x10) + struct.pack("<f", value) + bytes(0x40))
            w.write(va, struct.pack("<Q", dvar))
        w.write(SLOPE_SCALE, bytes([slope]))
    return run


def offset_inputs():
    out = []
    for values in ((-1.0, -1.0, 1.0), (-4.0, -16.0, 0.25), (2.5, 3.0, 7.0), (0.0, 0.0, 0.0)):
        for slope in (0, 1):
            for bits in (0, 0x10, 0x20, 0x30, 0xFFFFFFCF, 0xFFFFFFFF):
                out.append({"args": [D.DEVICE, bits], "setup": dvar_setup(values, slope)})
    return out


def state_setup(active0, active1, ref0, alpha_ref):
    ref1 = rng.randrange(1 << 32)

    def run(w):
        dvar_setup((-1.0, -2.0, 1.0), 1)(w)
        w.write(STATE, bytes(0xBB0))
        w.write(STATE + 0x110, struct.pack("<Q", D.DEVICE))
        w.write(STATE + 0xB90, bytes([alpha_ref]))
        w.write(STATE + 0xB94, struct.pack("<IIII", ref0, ref1, active0, active1))
    return run


def change0_inputs():
    out = []
    words = [0, 0x100, 0x800, 0x1000, 0x2000, 0x3000, 0x3800, 0x4000, 0x8000, 0xC000, 0x8000000, 0x10000000,
             0x40000000, 0x80000000, 0x1000700 | 0x51, 0x0000_0352, 0x7FFFFFF, 0xFFFFFFFF]
    for new in words:
        for active in (0, 0x1000, 0x3000 | 0x200 | 0x2000000, 0xFFFFFFFF):
            for ref in (0, 0x100, 0x7000700):
                out.append({"args": [STATE, new], "setup": state_setup(active, 0, ref, 0x80)})
    for _ in range(150):
        new, active = rng.randrange(1 << 32), rng.randrange(1 << 32)
        if rng.random() < 0.3:
            new = active ^ (1 << rng.randrange(32))
        out.append({"args": [STATE, new], "setup": state_setup(active, 0, rng.randrange(1 << 32),
                                                               rng.choice((0, 0x80, 0x33)))})
    return out


def change1_inputs():
    out = []
    words = [0, 1, 2, 4, 8, 0xC, 0x10, 0x20, 0x30, 0x40, 0x80, 0xC0, 0x40 | 0x1FF00, 0xC0 | 0x1FF00000,
             0x40 | 0xE0000, 0xC0 | 0xE0000000, 0xFFFFFFFF]
    for new in words:
        for active in (0, 0x40, 0xC0 | 0x12345600, 0xFFFFFFFF):
            out.append({"args": [STATE, new], "setup": state_setup(0, active, 0, 0)})
    for _ in range(150):
        new, active = rng.randrange(1 << 32), rng.randrange(1 << 32)
        if rng.random() < 0.3:
            new = active ^ (1 << rng.randrange(32))
        out.append({"args": [STATE, new], "setup": state_setup(0, active, 0, 0)})
    return out


DECODE_TABLE = 0x1447FF770
CONTEXT = D.OBJECTS + 0x1E0000
DECODE = [rng.randrange(1 << 32) & ~0x4000000 for _ in range(32)]


def sampler_setup(cached, image_srgb, same_image):
    """cached: (byte, decoded) the state holds for the sampler; same_image: the state already has this image."""
    def run(w):
        D.make_device(w)
        w.write(DECODE_TABLE, struct.pack("<32I", *DECODE))
        image = D.OBJECTS + 0x1D0000
        w.write(image, struct.pack("<Q", 0x7E570000) + bytes([2, 3, 4, image_srgb]) + bytes(4))
        state = bytearray(0xBB8)
        struct.pack_into("<Q", state, 0x110, D.DEVICE)
        for i in range(20):
            state[i] = cached[0]
            struct.pack_into("<I", state, 0x20 + 4 * i, cached[1])
            struct.pack_into("<Q", state, 0x70 + 8 * i, image if same_image else 0x1111)
        w.write(STATE, bytes(state))
        w.write(CONTEXT, struct.pack("<QQ", 0, STATE))
    return run


def decode(byte, srgb):
    return ((((byte & 0x80) | 0x54) * 2 | (byte & 0x40)) * 2 | (byte & 0x20)) << 16 | DECODE[byte & 0x1F] | (srgb & 1) << 26


def set_sampler_inputs():
    out = []
    image = D.OBJECTS + 0x1D0000
    for index in (0, 5, 15, 0x80000000, 0x80000003):
        for byte in (0, 0x1F, 0x20, 0x40, 0x80, 0xE5, 0xFF):
            for srgb in (0, 1, 3):
                for cached in ((byte, decode(byte, srgb)), (byte, decode(byte, srgb ^ 1)), (byte ^ 1, decode(byte, srgb)),
                               (byte ^ 1, rng.randrange(1 << 32))):
                    for same in (0, 1):
                        out.append({"args": [CONTEXT, index, byte, image], "setup": sampler_setup(cached, srgb, same)})
    return out


CASES = [
    {"name": "R_HW_SetFrontStencilOp", "ret": "void", "builds": ["iw5mp_ship"], "inputs": stencil_inputs()},
    {"name": "R_HW_SetBackStencilOp", "ret": "void", "builds": ["iw5mp_ship"], "inputs": stencil_inputs()},
    {"name": "sub_140200340", "ret": "void", "builds": ["iw5mp_ship"], "inputs": state_inputs(),
     "fakes": {"R_ForceSetPolygonOffset": lambda mu: None},
     "observe": {"R_ForceSetPolygonOffset": "xi"}},
    {"name": "R_HW_SetSamplerState", "ret": "uint", "builds": ["iw5mp_ship"], "inputs": sampler_inputs()},
    {"name": "R_HW_ForceSamplerState", "ret": "void", "builds": ["iw5mp_ship"], "inputs": force_inputs()},
    {"name": "R_HW_SetBlend", "ret": "void", "builds": ["iw5mp_ship"], "inputs": blend_inputs()},
    {"name": "R_ForceSetPolygonOffset", "ret": "void", "builds": ["iw5mp_ship"], "inputs": offset_inputs()},
    {"name": "R_ChangeState_0", "ret": "void", "builds": ["iw5mp_ship"], "inputs": change0_inputs()},
    {"name": "R_ChangeState_1", "ret": "void", "builds": ["iw5mp_ship"], "inputs": change1_inputs()},
    {"name": "R_SetSampler", "ret": "void", "builds": ["iw5mp_ship"], "inputs": set_sampler_inputs()},
    {"name": "R_SetSamplerState", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [STATE, index, byte], "setup": sampler_setup(cached, 0, 1)}
                for index in (0, 15, 0x80000000, 0x80000003) for byte in (0, 0x1F, 0x20, 0x40, 0x80, 0xE5, 0xFF)
                for cached in ((byte, decode(byte, 0)), (byte ^ 1, decode(byte, 0)), (byte ^ 1, decode(byte, 1)),
                               (byte ^ 1, rng.randrange(1 << 32)))]},
]


# The viewport, scissor, depth range, sampler, stream and draw helpers: the state in OBJECTS at STATE.
def plain_state(fields):
    def run(w):
        D.make_device(w)
        w.write(0x14442EBC8, bytes(24))
        state = bytearray(0xBE0)
        struct.pack_into("<Q", state, 0x110, D.DEVICE)
        for offset, fmt, value in fields:
            struct.pack_into(fmt, state, offset, *value)
        w.write(STATE, bytes(state))
        w.write(CONTEXT, struct.pack("<QQ", 0x0, STATE))
    return run


def viewport_fields():
    return [(0xBB8, "<4i", tuple(rng.randrange(-50, 3000) for _ in range(4))),
            (0xBC8, "<4i", tuple(rng.randrange(0, 4000) for _ in range(4))),
            (0x184, "<iff", (rng.randrange(3), 0.5, 0.25))]


def rects():
    return [struct.pack("<4i", *(rng.randrange(-100, 5000) for _ in range(4))) for _ in range(30)] + [bytes(16)]


def streams_fields(s0, s1):
    return [(0x128, "<I4xQI", s0), (0x140, "<I4xQI", s1)]


CASES += [
    {"name": "R_ChangeDepthRange", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [STATE, t], "setup": plain_state(viewport_fields())} for t in (0, 1, 2, -1) for _ in range(10)]},
    {"name": "R_HW_SetScissor", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [STATE, r], "setup": plain_state(viewport_fields())} for r in rects()]},
    {"name": "R_HW_DisableScissor", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [STATE], "setup": plain_state(viewport_fields())} for _ in range(5)]},
    {"name": "R_HW_EnableScissor2D", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [STATE, r], "setup": plain_state(viewport_fields())} for r in rects()]},
    {"name": "R_HW_EnableScissor", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [CONTEXT, r], "setup": plain_state(viewport_fields())} for r in rects()],
     "fakes": {"sub_1401FF360": D.log_pointed("sub_1401FF360", 16)}},
    {"name": "R_DisableSampler", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [STATE, i], "setup": plain_state([(0x70, "<20Q", tuple(range(1, 21)))])} for i in range(20)]},
    {"name": "R_DrawIndexedPrimitive", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [STATE + 0x110, struct.pack("<3i", *(rng.randrange(1 << 31) for _ in range(3)))],
                 "setup": plain_state([])} for _ in range(20)]},
    {"name": "R_ClearAllStreamSources", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [STATE + 0x110], "setup": plain_state(streams_fields(a, b))}
                for a in ((0, 0, 0), (0, 0x1234, 0), (0, 0, 8), (16, 0, 0), (16, 0x99, 4))
                for b in ((0, 0, 0), (0, 7, 0), (4, 0, 0), (0, 0, 1))]},
    {"name": "sub_140200660", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [D.DEVICE], "setup": plain_state([])}]},
]
