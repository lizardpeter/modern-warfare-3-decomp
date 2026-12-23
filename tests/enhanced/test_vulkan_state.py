"""The Vulkan renderer's reading of the game's state (enhanced/gfx_vk/d3d9_state.cpp, docs/vulkan.md) against the original.

The original functions that turn state words into Direct3D calls (R_ChangeState_0, R_ChangeState_1) run on a fake device that keeps what it was given. What the device then holds is
turned into Vulkan's terms here, from Direct3D's documentation, and must be what the enhanced code makes of the same
words. That Vulkan then draws what Direct3D would is tests/vulkan/test_state.cpp's part.
"""
import random
import struct

import fake_d3d9 as D
from unicorn import x86_const as X

STATE = D.OBJECTS + 0x180000
OUT = D.OBJECTS + 0x182000
KEY = D.OBJECTS + 0x183000
RS = {"ZENABLE": 7, "FILLMODE": 8, "ZWRITEENABLE": 14, "ALPHATESTENABLE": 15, "SRCBLEND": 19, "DESTBLEND": 20, "CULLMODE": 22,
      "ZFUNC": 23, "ALPHAREF": 24, "ALPHAFUNC": 25, "ALPHABLENDENABLE": 27, "STENCILENABLE": 52, "STENCILFAIL": 53,
      "STENCILZFAIL": 54, "STENCILPASS": 55, "STENCILFUNC": 56, "COLORWRITEENABLE": 168, "BLENDOP": 171, "CCW_STENCILFAIL": 186,
      "CCW_STENCILZFAIL": 187, "CCW_STENCILPASS": 188, "CCW_STENCILFUNC": 189, "SRGBWRITEENABLE": 194, "SRCBLENDALPHA": 207,
      "DESTBLENDALPHA": 208, "BLENDOPALPHA": 209}
# Direct3D's values as Vulkan's: D3DBLEND, D3DBLENDOP, D3DSTENCILOP, D3DCULL (front faces clockwise)
BLEND = {1: 0, 2: 1, 3: 2, 4: 3, 5: 6, 6: 7, 7: 8, 8: 9, 9: 4, 10: 5}
BLEND_OP = {1: 0, 2: 1, 3: 2, 4: 3, 5: 4}
STENCIL_OP = {1: 0, 2: 1, 3: 2, 4: 3, 5: 4, 6: 5, 7: 6, 8: 7}
CULL = {1: 0, 2: 1, 3: 2}


def after(result, address, before):
    """The bytes from address on after a call, which the harness gives as what was written over `before`."""
    assert not isinstance(result[0], str), result[0]
    out = bytearray(before)
    for i in range(len(out)):
        written = result[2].get(address + i)
        if written is not None:
            out[i] = written if isinstance(written, int) else written[0]
    return out


def described(ctx, active, ref0, srgb_in_shader):
    """What the renderer makes of the kept words: the four structures' fields by name."""
    m = ctx.m
    kept = struct.pack("<2I", *active)
    result = m.call(ctx.enhanced("GfxVkD3d9_ReadStateBits"), [KEY, ref0, OUT], "void",
                    lambda w: (w.write(KEY, kept), w.write(OUT, bytes(8))))
    words = struct.unpack("<2I", after(result, OUT, bytes(8)))
    key = struct.pack("<2I2f2IfI", *words, 0.0, 0.0, 255, 0, 16777216.0, srgb_in_shader)
    filled = b"\xCC" * 0x500
    result = m.call(ctx.enhanced("GfxVkD3d9_Describe"), [KEY, OUT, OUT + 0x200, OUT + 0x300, OUT + 0x400], "void",
           lambda w: (w.write(KEY, key), w.write(OUT, filled)))
    raw = bytes(after(result, OUT, filled))
    blend = struct.unpack_from("<8I", raw, 8)  # after the id and alphaToCoverage: the first target
    test, write, stencil = raw[0x204], raw[0x205], raw[0x206]
    compare = struct.unpack_from("<I", raw, 0x208)[0]
    front, back = struct.unpack_from("<7I", raw, 0x20C), struct.unpack_from("<7I", raw, 0x228)
    polygon, cull = struct.unpack_from("<II", raw, 0x304)
    return {"blend": blend, "depth": (test, write, compare), "stencil": (stencil, front[:4], back[:4]),
            "raster": (polygon, cull, raw[0x30C]), "variant": struct.unpack_from("<5I", raw, 0x400)}


def from_device(rs, srgb_in_shader):
    """The same from the render states the original left on the device."""
    g = lambda name: rs[RS[name]]
    enabled = g("ALPHABLENDENABLE")
    # VkPipelineColorBlendAttachmentState's order; without blending the factors mean nothing and are 0
    blend = (1, BLEND[g("SRCBLEND")], BLEND[g("DESTBLEND")], BLEND_OP[g("BLENDOP")], BLEND[g("SRCBLENDALPHA")],
             BLEND[g("DESTBLENDALPHA")], BLEND_OP[g("BLENDOPALPHA")]) if enabled else (0,) * 7
    depth = (1, g("ZWRITEENABLE"), g("ZFUNC") - 1) if g("ZENABLE") else (0, 0, 0)
    face = lambda p: (STENCIL_OP[g(p + "FAIL")], STENCIL_OP[g(p + "PASS")], STENCIL_OP[g(p + "ZFAIL")], g(p + "FUNC") - 1)
    stencil = (1, face("STENCIL"), face("CCW_STENCIL")) if g("STENCILENABLE") else (0, (0,) * 4, (0,) * 4)
    alpha = (g("ALPHAFUNC") - 1, g("ALPHAREF"), 255) if g("ALPHATESTENABLE") else (7, 0, 0)
    return {"blend": blend + (g("COLORWRITEENABLE"),), "depth": depth, "stencil": stencil,
            "raster": ({3: 0, 2: 1}[g("FILLMODE")], CULL[g("CULLMODE")], 0),
            "variant": alpha + (g("SRGBWRITEENABLE") if srgb_in_shader else 0, 0)}


def random_words(rng):
    factor = lambda: rng.randrange(1, 11)
    bits0 = rng.randrange(1, 4) << 14 | rng.randrange(4) << 27 | rng.randrange(2) << 30 | rng.randrange(2) << 31
    bits0 |= rng.choice((0x800, 0x800, 0, 0x1000, 0x2000, 0x3000))
    if rng.randrange(3):
        bits0 |= factor() | factor() << 4 | rng.randrange(1, 6) << 8
        if rng.randrange(2):  # alpha blended apart from colour
            bits0 |= factor() << 16 | factor() << 20 | rng.randrange(1, 6) << 24
    # with the depth or the alpha test off, its function's field is 0 (the original ORs the last one in)
    bits1 = rng.choice((0, 1, 2, 4, 5, 8, 9, 12, 13)) | rng.choice((0, 0x40, 0xC0)) \
        | rng.getrandbits(24) << 8
    return bits0, bits1


def check_state_words(ctx):
    """500 state changes in a row, as the renderer makes them: each depends on what the last ones left."""
    m, rng = ctx.m, random.Random(3)
    rs = {}

    def set_render_state(mu):
        rs[mu.reg_read(X.UC_X86_REG_RDX) & 0xFFFFFFFF] = mu.reg_read(X.UC_X86_REG_R8) & 0xFFFFFFFF
        return 0

    cache = bytearray(0xBE0)
    struct.pack_into("<Q", cache, 0x110, D.DEVICE)
    words = [random_words(rng) for _ in range(540)]
    for count, bits in enumerate(words):
        def setup(w, cache=bytes(cache)):
            D.make_device(w, {"SetRenderState": set_render_state})
            w.write(STATE, cache)
            for name in ("r_polygonOffsetScale", "r_polygonOffsetBias", "r_polygonOffsetBiasMult"):
                w.write(DATA[name], struct.pack("<Q", w.alloc(bytes(0x40))))
        for name, value in (("R_ChangeState_0", bits[0]), ("R_ChangeState_1", bits[1])):
            result = m.call(ctx.original(name), [STATE, value], "void", setup)
            cache = after(result, STATE, cache)
            if name == "R_ChangeState_1":
                # R_SetState's part: the words asked for are the reference from now on
                struct.pack_into("<2I", cache, 0xB94, *bits)

            def setup(w, cache=bytes(cache)):
                D.make_device(w, {"SetRenderState": set_render_state})
                w.write(STATE, cache)
                for dvar in ("r_polygonOffsetScale", "r_polygonOffsetBias", "r_polygonOffsetBiasMult"):
                    w.write(DATA[dvar], struct.pack("<Q", w.alloc(bytes(0x40))))
        active = struct.unpack_from("<2I", cache, 0xB9C)
        if count < 40:  # until every render state has been set at least once
            continue
        for shader in (0, 1):
            got, want = described(ctx, active, bits[0], shader), from_device(rs, shader)
            assert got == want, (f"words {bits[0]:08x} {bits[1]:08x} (kept as {active[0]:08x} {active[1]:08x}):\n"
                                 + "\n".join(f"  {k}: {got[k]}, Direct3D has {want[k]}" for k in got if got[k] != want[k]))


def data_addresses(ctx):
    import symbols
    return {symbols.scoped_name(s): va for s, (va, kind) in symbols.table(ctx.build).items() if kind != "function"}


DATA = {}


def with_data(check):
    def run(ctx):
        DATA.update(data_addresses(ctx))
        check(ctx)
    run.__name__ = check.__name__
    return run


BUILDS = ["iw5mp_ship"]
CHECKS = [with_data(check_state_words)]
