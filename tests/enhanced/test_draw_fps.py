"""P0027 (B0018): cg_drawFPS draws again.

- Off draws nothing (the frame's time is still recorded).
- Simple: the frame rate over the last half second; SimpleRanges adds the lowest and highest of the last second;
  Verbose adds the average and longest frame in milliseconds; cg_drawFPSLabels off drops the labels.
- Right-aligned in the top right corner, in the console font, shadowed.
"""
import struct

from unicorn import x86_const as x86

from test_mouse import dll_static

BUILDS = ["iw5mp_ship"]
PATCH = "P0027"
FREQ = 10_000_000
FRAMES = 2048
CG_DRAWFPS, CG_DRAWFPS_LABELS, CLS = 0x1407E92E0, 0x1407E92F8, 0x141128D10
NOW = {}


def frames_setup(mode, labels, times, last=10**9, shown=0):
    base = dll_static("s_fps")

    def run(w):
        state = bytearray(32 + 4 * FRAMES + 96)
        struct.pack_into("<qqqii", state, 0, FREQ, last, shown, len(times), len(times) % FRAMES)
        for i, t in enumerate(times):
            struct.pack_into("<f", state, 32 + 4 * i, t)
        w.write(base, bytes(state))
        w.ptr(CG_DRAWFPS, w.alloc(bytes(0x10) + struct.pack("<i", mode) + bytes(0x4C)))
        w.ptr(CG_DRAWFPS_LABELS, w.alloc(bytes(0x10) + bytes([int(labels)]) + bytes(0x4F)))
        font = w.alloc(struct.pack("<Qi", 0, 16) + bytes(0x20))
        w.ptr(CLS + 0x178, font)
        w.u32(CLS + 0x188, 1920)
        w.u32(CLS + 0x18C, 1080)
    return run


def imports(ctx):
    def qpc(m, mu):
        mu.mem_write(mu.reg_read(x86.UC_X86_REG_RCX), struct.pack("<q", NOW["t"]))
        mu.reg_write(x86.UC_X86_REG_RAX, 1)
    ctx.imports({"kernel32.dll!QueryPerformanceCounter": (qpc, 0)})


def draw(ctx, mode, labels, times, step):
    imports(ctx)
    NOW["t"] = 10**9 + int(step * FREQ)
    fakes = ctx.hooks({"R_AddCmdDrawText": lambda mu: 0, "R_GetCharacterGlyph": lambda mu: 0})
    observe = ctx.hooks({"R_AddCmdDrawText": "siqfffffqi"})
    r = ctx.m.call(ctx.enhanced("CG_DrawFPS"), [], "void", frames_setup(mode, labels, times), fakes, observe)
    assert not isinstance(r[0], str), r[0]
    count = struct.unpack("<i", bytes(r[2].get(dll_static("s_fps") + 24 + i, struct.pack("<i", len(times))[i:i + 1])[0]
                                      for i in range(4)))[0]
    return [(c[1].decode(), c) for c in r[3]], count


def check_modes(ctx):
    steady = [1 / 333] * 400
    hitch = [1 / 333] * 300 + [0.020] + [1 / 333] * 20
    got, count = draw(ctx, 0, True, steady, 1 / 333)
    assert not got and count == 401, (got, count)
    got, _ = draw(ctx, 1, True, steady, 1 / 333)
    assert [g[0] for g in got] == ["333 FPS"], got
    got, _ = draw(ctx, 1, False, steady, 1 / 333)
    assert [g[0] for g in got] == ["333"], got
    got, _ = draw(ctx, 2, True, hitch, 1 / 333)
    assert [g[0] for g in got] == ["322 FPS  50-333"], got
    got, _ = draw(ctx, 3, True, hitch, 1 / 333)
    assert [g[0] for g in got] == ["322 FPS  50-333  3.06 ms avg  20.00 ms max"], got
    got, _ = draw(ctx, 4, False, steady, 1 / 333)
    assert [g[0] for g in got] == ["333  333-333  3.00 / 3.00"], got
    _, call = got[0]
    f = lambda v: struct.unpack("<f", struct.pack("<I", v))[0]
    assert call[3] != 0 and call[10] == 3 and f(call[4]) < 1920 and f(call[5]) < 100, call


CHECKS = [check_modes]
