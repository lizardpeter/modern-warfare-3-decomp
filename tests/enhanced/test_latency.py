"""P0048 (B0058-B0060): the frame waits before it reads its input, with Vulkan.

- Com_Frame's call to Com_Frame_Try_Block_Function goes to Enhanced_ComFrame (the loader's call hook table), which starts the
  frame (R_LatencyFrameStart) and then runs it.
- Without Vulkan R_LatencyFrameStart and R_LatencyInputRead do nothing at all, and there is no line for cg_drawFPS.
- After a frame that waited at its start, R_SyncGpu, called in the middle of it, waits for nothing: it takes the mark, leaves no
  part of Com_Frame's wait behind, and has R_CheckLostDevice called and the sound updated where the original does.
- The render thread's and the front end's replacements tell which frame they are about: Vk_RB_BeginFrame only for a frame that
  will be shown, Vk_sub_1401DF650 around the engine's own count.
The waits themselves are tests/vulkan/engine/test_latency_frame.cpp's, the vendors' drivers test_latency_driver.cpp's.
"""
import struct

from unicorn import x86_const as X

import test_r_init as tr
from runtime_link import CALL_HOOK_SIZE, CALL_HOOKS
from test_mouse import dll_static

BUILDS = ["iw5mp_ship"]
PATCH = "P0048"
SYNCED = "?r_frameSynced@@3_NA"


def check_latency_hook_in_the_table(ctx):
    h = next(h for h in CALL_HOOKS if h.hook == "Enhanced_ComFrame")
    assert (h.site, h.callee) == (0x26C252, 0x26C2D0)
    table = ctx.recon.exports["iw5_call_hooks"]
    frame = ctx.original("Com_Frame_Try_Block_Function")
    base = frame - h.callee
    for i in range(struct.unpack("<Q", bytes(ctx.m.mu.mem_read(table, 8)))[0]):
        rva, target, original = struct.unpack("<QQ5s3x", bytes(ctx.m.mu.mem_read(table + 8 + CALL_HOOK_SIZE * i, CALL_HOOK_SIZE)))
        if rva == h.site:
            assert target == ctx.enhanced("Enhanced_ComFrame")
            assert struct.unpack("<Bi", original) == (0xE8, frame - (base + h.site + 5))
            return
    raise AssertionError("no call hook at Com_Frame's call")


def check_latency_waits_come_first(ctx):
    order = []
    fakes = ctx.hooks({"R_LatencyFrameStart": lambda mu: order.append("waits"),
                       "Com_Frame_Try_Block_Function": lambda mu: order.append("frame")})
    got = ctx.m.call(ctx.enhanced("Enhanced_ComFrame"), [], "void", None, fakes, {})
    assert not isinstance(got[0], str), got[0]
    assert order == ["waits", "frame"], order


def check_latency_nothing_without_vulkan(ctx):
    """dx.device is Direct3D's own device here, and the modes' settings were never registered."""
    def setup(w):
        w.write(0x1444326C0, struct.pack("<Q", 0x5150))
    for name in ("R_LatencyFrameStart", "R_LatencyInputRead"):
        got = ctx.m.call(ctx.enhanced(name), [], "void", setup, {}, {})
        assert not isinstance(got[0], str), (name, got[0])
        exe = [hex(a) for a in got[2] if 0x140000000 <= a < 0x150000000 and not 0x1444326C0 <= a < 0x1444326C8]
        assert not exe and dll_static(SYNCED) not in got[2], (name, exe[:8])
    got = ctx.m.call(ctx.enhanced("R_LatencyText"), [b"\xCC" * 128, 128], "int", None, {}, {})
    assert got[0] & 0xFF == 0, got[0]


def check_latency_sync_in_the_middle(ctx):
    synced = dll_static(SYNCED)
    for sound, shows in ((0, 1), (1, 1), (1, 0)):  # shows: R_CheckLostDevice's answer, false while the window changes
        calls = []

        def setup(w, sound=sound):
            w.write(synced, b"\x01")
            w.write(tr.G["g_sceneUpdateSound"], struct.pack("<i", sound))
            w.write(tr.G["g_maxFpsWaitTime"], struct.pack("<i", 3))
        unexpected = {n: (lambda n: lambda mu: calls.append(n))(n) for n in
                      ("Sys_Milliseconds", "sub_1401E04D0", "Sys_IsRendererReady2", "R_ProcessWorkerCmdsWithTimeout",
                       "CL_UpdateSound")}
        # the main thread's only one in a match: full screen, losing the focus and HDR are seen to there (P0050, P0051)
        unexpected["R_CheckLostDevice"] = lambda mu, shows=shows: calls.append("R_CheckLostDevice") or shows
        got = ctx.m.call(ctx.enhanced("R_SyncGpu"), [0], "void", setup, ctx.hooks(unexpected), {})
        assert not isinstance(got[0], str), got[0]
        assert calls == ["R_CheckLostDevice"] + ["CL_UpdateSound"] * (sound and shows), calls
        value = lambda va: struct.unpack("<i", bytes(got[2].get(va + i, b"\x99")[0] for i in range(4)))[0]
        assert value(tr.G["g_maxFpsWaitTime"]) == 0 and got[2][synced][0] == 0, "the mark, or a wait, was left"
        assert not (sound and shows) or value(tr.G["g_sceneUpdateSound"]) == 0


def check_latency_frames_named(ctx):
    order = []
    for flags in range(4):
        order.clear()
        fakes = ctx.hooks({"Vk_LatencyTaken": lambda mu: order.append(mu.reg_read(X.UC_X86_REG_RCX) & 0xFFFFFFFF),
                           "R_CheckDvarModified": lambda mu: 0, "sub_1401BC8F0": lambda mu: 0, "sub_1401C2DB0": lambda mu: 0})
        # the back end's data is the input's: a buffer as large as the fields it reads
        block = bytes(0x41A68) + struct.pack("<I", flags) + bytes(0x41A84 - 0x41A6C) + struct.pack("<i", 77) + bytes(0x100)
        got = ctx.m.call(ctx.enhanced("Vk_RB_BeginFrame"), [block], "void",
                         lambda w: w.write(0x1444326B8 + 0x3568, b"\x01"), fakes, {})
        assert not isinstance(got[0], str), got[0]
        assert order == ([77] if flags & 2 else []), (flags, order)

    order.clear()
    front = 41

    def setup(w):
        w.write(tr.G["g_frontEndSwapFrame"], struct.pack("<i", front))
        w.write(tr.G["g_gpuSwapFrame"], struct.pack("<i", front))
        w.write(0x144435C9C, struct.pack("<i", front))
        w.write(0x144440B80, struct.pack("<Q", 0))
    fakes = ctx.hooks({"Vk_LatencyHandsOver": lambda mu: order.append("hands over"), "sub_1401E04D0": lambda mu: order.append("GPU"),
                       "Vk_LatencyHandedOver": lambda mu: order.append(mu.reg_read(X.UC_X86_REG_RCX) & 0xFFFFFFFF)})
    got = ctx.m.call(ctx.enhanced("Vk_sub_1401DF650"), [], "void", setup, fakes, {})
    assert not isinstance(got[0], str), got[0]
    assert order == ["hands over", "GPU", 42], order


CHECKS = [check_latency_hook_in_the_table, check_latency_waits_come_first, check_latency_nothing_without_vulkan,
          check_latency_sync_in_the_middle, check_latency_frames_named]
