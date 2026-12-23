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


# R_SetViewport (1402010F0) and the viewport update sub_1401FF360: the source state (its viewport fields and code
# constants) and the state in OBJECTS, so the constants, their versions and the cached viewport are compared.
# R_Set3D is a logging fake.
SOURCE = D.OBJECTS + 0x1B0000


def viewport_world(source_fields, state_viewport, scale):
    scissor = tuple(rng.randrange(0, 2000) for _ in range(4))
    depth = rng.choice(((0.015625, 1.0), (0.0, 0.015625)))
    versions = [rng.randrange(0x10000) for _ in range(0x54)]

    def run(w):
        D.make_device(w)
        w.write(0x14418F160, struct.pack("<f", scale))
        source = bytearray(0x1830)
        struct.pack_into("<84H", source, 0x163C, *versions)
        for offset, fmt, value in source_fields:
            struct.pack_into(fmt, source, offset, *value)
        w.write(SOURCE, bytes(source))
        state = bytearray(0xBE0)
        struct.pack_into("<Q", state, 0x110, D.DEVICE)
        struct.pack_into("<ff", state, 0x188, *depth)
        struct.pack_into("<4i", state, 0xBB8, *scissor)
        struct.pack_into("<4i", state, 0xBC8, *state_viewport)
        w.write(STATE, bytes(state))
        w.write(CONTEXT, struct.pack("<QQ", SOURCE, STATE))
    return run


def viewport_update_inputs():
    out = []
    for _ in range(150):
        width, height = rng.choice(((1920, 1080), (1280, 720), (2560, 1440), (640, 480), (1, 1)))
        scene = (rng.randrange(0, 300), rng.randrange(0, 300), rng.randrange(1, width + 1), rng.randrange(1, height + 1))
        fields = [(0x17C0, "<i", (rng.choice((0, 1, 2, 3)),)), (0x17F8, "<4i", scene),
                  (0x180C, "<iii", (rng.choice((0, 1, 2)), width, height)), (0x181C, "<B", (rng.choice((0, 1, 1)),))]
        scale = rng.choice((1.0, 0.5, 0.75, 0.333, 0.0, 0.01, float("nan")))
        state_viewport = rng.choice((scene, (0, 0, width, height), (1, 2, 3, 4)))
        out.append({"args": [CONTEXT], "setup": viewport_world(fields, state_viewport, scale)})
    return out


def fake_set3d(mu):
    D.log_line(mu, f"R_Set3D {mu.reg_read(UX.UC_X86_REG_RCX):#x}")


from unicorn import x86_const as UX

CASES += [
    {"name": "R_SetViewport", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [STATE, struct.pack("<4i", *v)], "setup": viewport_world([], cached, 1.0)}
                for v in ((0, 0, 1920, 1080), (10, 20, 300, 400), (-5, 7, 1, 1))
                for cached in ((0, 0, 1920, 1080), (10, 20, 300, 400), (9, 9, 9, 9))]},
    {"name": "sub_1401FF360", "ret": "void", "builds": ["iw5mp_ship"], "fakes": {"R_Set3D": fake_set3d},
     "inputs": viewport_update_inputs()},
]


def stream_cases():
    out = []
    for s0 in ((0, 0, 0), (0x20, 0x5000, 0), (0x20, 0x5000, 0x40)):
        for s1 in ((0, 0, 0), (8, 0x6000, 0)):
            for vb, offset, stride in ((0x5000, 0, 0x20), (0x5000, 0x40, 0x20), (0, 0, 0), (0x7000, 4, 0x2C)):
                out.append(({"s0": s0, "s1": s1}, vb, offset, stride))
    return out


CASES += [
    {"name": "R_SetStreamSource", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [STATE + 0x110, vb, offset, stride], "setup": plain_state(streams_fields(c["s0"], c["s1"]))}
                for c, vb, offset, stride in stream_cases()]},
    {"name": "sub_140200760", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [STATE, struct.pack("<IIQiiQQI4x", 0, 0, 0, 0, 0, vb, 0, stride)],
                 "setup": plain_state(streams_fields(c["s0"], c["s1"]))}
                for c, vb, offset, stride in stream_cases()]},
]


# R_SetRenderTarget (1402008D0): gfxRenderTargets filled with targets that share colour or depth surfaces in places,
# some with an image bound to samplers in the state.
RENDER_TARGETS = 0x144760E00


def render_target_world(targets, old_id, active_bits, bound):
    def run(w):
        D.make_device(w)
        table = b""
        for i, (image, color, depth) in enumerate(targets):
            table += struct.pack("<QQQII", image, color, depth, 640 + i, 480 + i)
        w.write(RENDER_TARGETS, table)
        source = bytearray(0x1830)
        struct.pack_into("<i", source, 0x17C0, 1)
        w.write(SOURCE, bytes(source))
        state = bytearray(0xBE0)
        struct.pack_into("<Q", state, 0x110, D.DEVICE)
        struct.pack_into("<iff", state, 0x184, 0, 0.015625, 1.0)
        struct.pack_into("<IIII", state, 0xB94, active_bits ^ 0x55, 0x77, active_bits, 0x99)
        struct.pack_into("<20Q", state, 0x70, *bound)
        struct.pack_into("<4i", state, 0xBC8, 5, 6, 7, 8)
        struct.pack_into("<i", state, 0xBD8, old_id)
        w.write(STATE, bytes(state))
        w.write(CONTEXT, struct.pack("<QQ", SOURCE, STATE))
    return run


def render_target_inputs():
    out = []
    for _ in range(120):
        colors = [0xC0100000 + rng.randrange(6) for _ in range(20)]
        depths = [rng.choice((0, 0xD0100000 + rng.randrange(4))) for _ in range(20)]
        images = [rng.choice((0, 0x1A000000 + i)) for i in range(20)]
        targets = list(zip(images, colors, depths))
        new_id = rng.randrange(16)
        old_id = rng.choice((16, new_id, rng.randrange(16)))
        bound = [rng.choice((0, images[new_id], 0x1B000000 + k)) for k in range(20)]
        bits = rng.randrange(1 << 32)
        out.append({"args": [CONTEXT, new_id], "setup": render_target_world(targets, old_id, bits, bound)})
    return out


CASES += [{"name": "R_SetRenderTarget", "ret": "void", "builds": ["iw5mp_ship"], "inputs": render_target_inputs()}]


# R_InitCmdBufState (140201DD0): a state full of junk, every sampler count the device caps give.
def init_state_world(pixel_count, vertex_count):
    junk = bytes(rng.randrange(256) for _ in range(0xBE0))
    decode = struct.pack("<32I", *(rng.randrange(1 << 26) for _ in range(32)))

    def run(w):
        D.make_device(w)
        w.write(DECODE_TABLE, decode)
        w.write(0x144435C7C, struct.pack("<f", -0.5))
        for va in (0x14442EBC8, 0x14442EBD0, 0x14442EBD8):
            w.write(va, struct.pack("<Q", w.alloc(bytes(0x10) + struct.pack("<f", -1.0) + bytes(0x40))))
        w.write(0x144432698, struct.pack("<I", pixel_count))
        w.write(0x14443269C, struct.pack("<I", vertex_count))
        state = bytearray(junk)
        struct.pack_into("<Q", state, 0x110, D.DEVICE)
        w.write(STATE, bytes(state))
    return run


CASES += [{"name": "R_InitCmdBufState", "ret": "void", "builds": ["iw5mp_ship"],
           "inputs": [{"args": [STATE], "setup": init_state_world(p, v)} for p in (4, 6, 16, 20) for v in (0, 4)]}]


# sub_1401B8160/8190/81C0: unbinding through dx.device (or no device) and forgetting it in gfxCmdBufState.
GLOBAL_STATE = 0x144191090


def unbind_world(with_device):
    def run(w):
        D.make_device(w)
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE if with_device else 0))
        state = bytearray(0xBE0)
        struct.pack_into("<Q", state, 0x158, 0xDEC1)
        struct.pack_into("<QQ", state, 0xBA8, 0x5A5A, 0x7B7B)
        w.write(GLOBAL_STATE, bytes(state))
    return run


CASES += [{"name": name, "ret": "void", "builds": ["iw5mp_ship"],
           "inputs": [{"args": [], "setup": unbind_world(d)} for d in (0, 1)]}
          for name in ("sub_1401B8160", "sub_1401B8190", "sub_1401B81C0")]


# R_LockIndexBuffer / R_UnlockIndexBuffer (1401C2B50 / 1401C2A40), R_SetIndexData (1401FBBE0) and R_SetVertexData
# (1401FC640): fake_d3d9's buffers, the dynamic buffer records in OBJECTS (their use is compared, as are the buffers'
# contents). Sys_DirectXFatalError is a logging fake.
DYN = D.OBJECTS + 0x1EC000  # three {used, total, buffer} records: the current index buffer, the pool's first, the vb


def fake_fatal(mu):
    D.log_line(mu, f"Sys_DirectXFatalError {mu.reg_read(UX.UC_X86_REG_RCX) & 0xFFFFFFFF:#x}")


def buffers_world(ib_used, ib_total, current_is_pool, vb_used, lock_result=0):
    cached = rng.randrange(3)  # the prim state's index buffer: none, the current one or the pool's

    def run(w):
        D.make_device(w)
        buffers = D.make_buffers(w, 3, lock_result)
        w.write(DYN, struct.pack("<iiQ", ib_used, ib_total, buffers[0]) + struct.pack("<iiQ", 0x55, 0x4000, buffers[1])
                + struct.pack("<iiQ", vb_used, 0x8000, buffers[2]))
        w.write(0x14419D138, struct.pack("<iiQ", 0, 0x4000, buffers[1]))
        w.write(0x14419D150, struct.pack("<Q", 0x14419D138 if current_is_pool else DYN))
        w.write(0x14419D1A8, struct.pack("<Q", DYN + 0x20))
        state = bytearray(0x50)
        struct.pack_into("<QQ", state, 0, D.DEVICE, (0, buffers[0], buffers[1])[cached])
        w.write(STATE + 0x110, bytes(state))
    return run


def index_inputs():
    out = []
    for used, total, tris in ((0, 0x1000, 4), (0x30, 0x1000, 4), (0xFF0, 0x1000, 8), (0x100, 0x1000, 0x500),
                              (0x7FE, 0x800, 1), (0, 0x10, 6)):
        for pool in (0, 1):
            data = struct.pack(f"<{tris * 3}H", *(rng.randrange(1 << 16) for _ in range(tris * 3)))
            out.append({"args": [STATE + 0x110, data, tris], "setup": buffers_world(used, total, pool, 0)})
    return out


def vertex_inputs():
    out = []
    for used in (0, 0x40, 0x1000):
        for count, stride in ((1, 0x20), (4, 0x20), (6, 0x14), (32, 0x2C)):
            data = bytes(rng.randrange(256) for _ in range(count * stride))
            out.append({"args": [STATE, data, count, stride], "setup": buffers_world(0, 0x1000, 0, used)})
    return out


CASES += [
    {"name": "R_LockIndexBuffer", "ret": "uint64", "builds": ["iw5mp_ship"], "fakes": {"Sys_DirectXFatalError": fake_fatal},
     "inputs": [{"args": [D.BUFFERS + 0x40 * b, off, size, flags], "setup": buffers_world(0, 0x1000, 0, 0, result)}
                for b in (0, 2) for off, size in ((0, 0x10), (0x200, 0x60)) for flags in (0x1000, 0x2000)
                for result in (0, 0x8876086C)]},
    {"name": "R_UnlockIndexBuffer", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [D.BUFFERS + 0x40 * b], "setup": buffers_world(0, 0x1000, 0, 0)} for b in range(3)]},
    {"name": "R_SetIndexData", "ret": "int", "builds": ["iw5mp_ship"], "inputs": index_inputs()},
    {"name": "R_SetVertexData", "ret": "int", "builds": ["iw5mp_ship"], "inputs": vertex_inputs()},
]


CASES += [
    {"name": "R_GetViewport", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [dict(i, args=[SOURCE, D.OBJECTS + 0x1E0100]) for i in viewport_update_inputs()]},
    {"name": "R_UpdateViewport", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [dict(i, args=[SOURCE, struct.pack("<4i", *(rng.randrange(-100, 3000) for _ in range(4)))])
                for i in viewport_update_inputs()[:60]]},
]


# Image_GetSurface (1401DB2C0), sub_1401B0120 (the render target copied into an image) and sub_1401B7110 (the
# occlusion queries), against fake_d3d9's objects. The critical section calls are logging fakes.
QUERIES = 0x1441905C0


def objects_world(create_result=0, target_id=3):
    def run(w):
        D.make_device(w)
        objects = D.make_objects(w, 40, create_result)
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        w.write(RENDER_TARGETS, b"".join(struct.pack("<QQQII", 0, 0xC0100000 + i, 0, 640, 480) for i in range(20)))
        image = D.OBJECTS + 0x1E8000
        w.write(image, struct.pack("<Q", objects[-1]) + bytes(8))
        state = bytearray(0xBE0)
        struct.pack_into("<Q", state, 0x110, D.DEVICE)
        struct.pack_into("<i", state, 0xBD8, target_id)
        w.write(STATE, bytes(state))
        w.write(CONTEXT, struct.pack("<QQ", 0, STATE))
        w.write(QUERIES, bytes(range(256)) * 2 + bytes(0x380 - 512))
    return run


def crit(name):
    return lambda mu: D.log_line(mu, f"{name} {mu.reg_read(UX.UC_X86_REG_RCX) & 0xFFFFFFFF:#x}")


CASES += [
    {"name": "Image_GetSurface", "ret": "uint64", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [D.OBJECTS + 0x1E8000], "setup": objects_world()}]},
    {"name": "sub_1401B0120", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [CONTEXT, D.OBJECTS + 0x1E8000], "setup": objects_world(0, t)} for t in (0, 3, 15)]},
    {"name": "sub_1401B7110", "ret": "void", "builds": ["iw5mp_ship"],
     "fakes": {"Sys_EnterCriticalSection": crit("Sys_EnterCriticalSection"),
               "Sys_LeaveCriticalSection": crit("Sys_LeaveCriticalSection")},
     "inputs": [{"args": [], "setup": objects_world(r)} for r in (0, 0x8876086C)]},
]


# R_SetRenderTargetSize (140200A80): every render target the exe has a viewport behaviour for.
def target_size_world(w):
    w.write(0x144760E00, b"".join(struct.pack("<QQQII", 0, 0, 0, 100 + i, 200 + i) for i in range(16)))
    w.write(SOURCE + 0x180C, struct.pack("<4i", -1, -2, -3, -4))


CASES += [{"name": "R_SetRenderTargetSize", "ret": "void", "builds": ["iw5mp_ship"],
           "inputs": [{"args": [SOURCE, i], "setup": target_size_world} for i in range(16)]}]


# R_ClearScreen (1401FEE70): each channel's rounding and limits, the flags, depth and stencil, and the rectangle.
COLOR, VIEWPORT = D.OBJECTS + 0x1E0000, D.OBJECTS + 0x1E0020


def clear_world(color, viewport=(0, 0, 0, 0)):
    def run(w):
        D.make_device(w)
        w.write(COLOR, struct.pack("<4f", *color))
        w.write(VIEWPORT, struct.pack("<4i", *viewport))
    return run


CLEAR_COLORS = [(0, 0, 0, 0), (1, 1, 1, 1), (0.25, 0.5, 0.75, 1), (-1, 2, -0.001, 1.002), (0.00195, 0.00197, 0.998, 0.9981),
                (float("nan"), 1e30, -1e30, float("inf"))]
CASES += [{"name": "R_ClearScreen", "ret": "void", "builds": ["iw5mp_ship"],
           "inputs": [{"args": [D.DEVICE, flags, COLOR, ("f", depth), stencil, 0], "setup": clear_world(c)}
                      for c in CLEAR_COLORS for flags, depth, stencil in ((1, 1.0, 0), (6, 0.5, 0xFF), (7, 0.015625, 0x80))]
           + [{"args": [D.DEVICE, 7, COLOR, ("f", 1.0), 1, VIEWPORT], "setup": clear_world((0.1, 0.2, 0.3, 0.4), v)}
              for v in ((0, 0, 1920, 1080), (10, -20, 640, 480), (0x7FFFFFFF, 1, 2, -3))]}]
