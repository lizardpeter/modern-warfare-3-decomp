"""P0047: the call hooks that tell the Vulkan renderer when a map's materials are known and when its loading screen could end
(enhanced/gfx_vk/engine/load_hooks.cpp).

- The three calls go to their hooks (the loader's call hook table, with the original calls' bytes).
- Material_OverrideTechniqueSets is always called, once; the renderer hears of it only when it had something to remap and
  did (it leaves the flag alone while another thread owns the renderer).
- CL_FirstSnapshot is called with its argument unless the renderer holds the loading screen, and always in a demo.
- With Direct3D the renderer's functions are the real ones, and do nothing: the calls are the original's.
"""
import struct

from runtime_link import CALL_HOOK_SIZE, CALL_HOOKS

BUILDS = ["iw5mp_ship"]
PATCH = "P0047"
DIRTY = 0x1444361C1
SITES = {0x10DCFA: ("Material_OverrideTechniqueSets", "Enhanced_OverrideTechniqueSets"),
         0x1F4805: ("Material_OverrideTechniqueSets", "Enhanced_OverrideTechniqueSets"),
         0xC71AB: ("CL_FirstSnapshot", "Enhanced_FirstSnapshot")}


def check_load_hooks_in_the_table(ctx):
    table, mu = ctx.recon.exports["iw5_call_hooks"], ctx.m.mu
    found = {}
    for i in range(struct.unpack("<Q", bytes(mu.mem_read(table, 8)))[0]):
        rva, target, original = struct.unpack("<QQ5s3x", bytes(mu.mem_read(table + 8 + CALL_HOOK_SIZE * i, CALL_HOOK_SIZE)))
        found[rva] = target, struct.unpack("<Bi", original)
    for site, (callee, hook) in SITES.items():
        h = next(h for h in CALL_HOOKS if h.site == site)
        base = ctx.original(callee) - h.callee
        assert found[site] == (ctx.enhanced(hook), (0xE8, ctx.original(callee) - (base + site + 5))), hex(site)


def _run(ctx, hook, args, spec, dirty=0):
    calls = []

    def noted(name, answer=None):
        def run(mu):
            from unicorn import x86_const as X
            calls.append((name, mu.reg_read(X.UC_X86_REG_RCX) & 0xFFFFFFFF) if name == "CL_FirstSnapshot" else name)
            return answer(mu) if callable(answer) else answer
        return run
    value, _, _, _ = ctx.m.call(ctx.enhanced(hook), args, "void", lambda w: w.u8(DIRTY, dirty),
                                ctx.hooks({name: noted(name, answer) for name, answer in spec.items()}), {})
    assert not str(value).startswith("fault"), value
    return calls


def check_materials_told_once_remapped(ctx):
    for dirty in (0, 1):
        for remaps in (False, True):
            clear = (lambda mu: mu.mem_write(DIRTY, b"\0")) if remaps else None
            calls = _run(ctx, "Enhanced_OverrideTechniqueSets", [],
                         {"Material_OverrideTechniqueSets": clear, "VkPipelines_ZoneLoaded": None}, dirty)
            want = ["Material_OverrideTechniqueSets"] + ["VkPipelines_ZoneLoaded"] * (dirty and remaps)
            assert calls == want, (dirty, remaps, calls)


def check_first_snapshot_held(ctx):
    for client in (0, 1):
        for demo in (0, 1):
            for hold in (0, 1):
                calls = _run(ctx, "Enhanced_FirstSnapshot", [client],
                             {"CL_FirstSnapshot": None, "CL_Demo_IsPlaying": demo, "VkPipelines_HoldLoading": hold})
                assert calls.count(("CL_FirstSnapshot", client)) == (demo or not hold), (client, demo, hold, calls)
                assert ("VkPipelines_HoldLoading" in calls) == (not demo), (client, demo, hold, calls)


def check_direct3d_only_makes_the_calls(ctx):
    calls = _run(ctx, "Enhanced_OverrideTechniqueSets", [],
                 {"Material_OverrideTechniqueSets": lambda mu: mu.mem_write(DIRTY, b"\0"), "DB_EnumXAssets_FastFile": None}, 1)
    assert calls == ["Material_OverrideTechniqueSets"], calls
    calls = _run(ctx, "Enhanced_FirstSnapshot", [0], {"CL_FirstSnapshot": None, "CL_Demo_IsPlaying": 0})
    assert calls == ["CL_Demo_IsPlaying", ("CL_FirstSnapshot", 0)], calls


CHECKS = [check_load_hooks_in_the_table, check_materials_told_once_remapped, check_first_snapshot_held,
          check_direct3d_only_makes_the_calls]
