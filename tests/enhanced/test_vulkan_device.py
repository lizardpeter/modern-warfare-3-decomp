"""The Vulkan versions of the device's life, of what lets go of Direct3D's objects and of the frame's end
(enhanced/gfx_vk/engine: r_device.cpp, r_release.cpp, rb_occlusion.cpp, rb_draw3d.cpp, rb_backend.cpp) against the originals,
the way test_vulkan_frame.py compares: on the originals' own test inputs, with the engine layer's calls passed on to the fake
Direct3D device. What only Direct3D has (adapters, lost devices, caps) isn't compared; each check says what it leaves out."""
import struct

import fake_d3d9 as D
import test_r_buffers as buffers
import test_r_device as device
import test_r_image as image
import test_r_material as material
import test_r_misc as misc
import test_r_rendercmds as rendercmds
import test_r_state as state
import test_r_video_convert as video
import test_rb_backend as backend
import test_rb_draw3d as draw3d
import test_rb_query as query
from test_vulkan_frame import SLOT, arg, compare, u32, with_addresses

BUILDS = ["iw5mp_ship"]
DX = 0x1444326B8
SWAP_CHAIN = DX + 0x3580


def quad(mu, va):
    return struct.unpack("<Q", bytes(mu.mem_read(va, 8)))[0]


def objects(layer):
    """The engine layer's calls on an object, whichever of the fakes' interfaces it is: the stub in its table says."""
    def on(slot, *kinds, null=False):
        """kinds: "a" an address, "i" a number."""
        def run(mu):
            this = arg(mu, 0)
            if not this:
                assert null, "a null object"
                return 0
            interface = layer.m._stub_names[quad(mu, quad(mu, this) + 8 * slot) + 2].split("#")[0]
            values = [arg(mu, 1 + i) if k == "a" else u32(arg(mu, 1 + i)) for i, k in enumerate(kinds)]
            return layer.com(mu, interface, slot, this, *values)[0]
        return run

    def quiet(fn):
        return lambda mu: (fn(mu), None)[1]

    def clear(mu):
        # (flags, rects, count, color, z, stencil, srgb), and Direct3D's (count, rects, flags, color, z, stencil)
        rects = bytes(mu.mem_read(arg(mu, 1), 16)) if arg(mu, 1) else 0
        layer.device(mu, "Clear", u32(arg(mu, 2)), rects, u32(arg(mu, 0)), u32(arg(mu, 3)), u32(arg(mu, 4)), u32(arg(mu, 5)))
        return 1
    release = quiet(on(2, null=True))
    return {"VkGeometryBuffer_Release": release, "VkTexture_Release": release, "VkQuery_Release": release,
            "VkTexture_AddReference": quiet(on(1)), "VkQuery_Issue": quiet(on(6, "i")), "VkQuery_GetData": on(7, "a", "i", "i"),
            "VkTargets_Clear": clear, "VkFrame_Present": lambda mu: D.log_line(mu, "present"),
            "VkWindow_AnswerMessages": lambda mu: None, "VkWindow_Ends": lambda mu: None,
            "VkHdr_RegisterDvars": lambda mu: None, "VkWindow_SetFullscreen": lambda mu: D.log_line(mu, "windowed"),
            "VkRenderer_WaitIdle": lambda mu: D.log_line(mu, "idle"), "VkDraw_Shutdown": lambda mu: D.log_line(mu, "forget draws"),
            "VkRenderer_Stop": lambda mu: D.log_line(mu, "stop"),
            # Vulkan's own settings (P0047, P0049)
            "VkPipelines_RegisterDvars": lambda mu: None, "VkLatch_RegisterDvars": lambda mu: None}


def well(module, name):
    """The case with a device that is never lost, and whose presents work: Vulkan's."""
    case = next(c for c in module.CASES if c["name"] == name)

    def on_a_good_device(setup):
        def run(w):
            setup(w)
            w.write(DX + 0x3568, b"\0")
            w.m.on_import(f"IDirect3DDevice9#{SLOT['TestCooperativeLevel']}", D._logger(w.m, "TestCooperativeLevel", 0, None))
            if name == "RB_SwapBuffers":
                w.m.on_import("IDirect3DObject9#3", lambda mu: D.log_line(mu, "present"))
        return run
    return type("M", (), {"CASES": [{**case, "inputs": [{**i, "setup": on_a_good_device(i["setup"])} for i in case["inputs"]]}]})


def same(ctx, module, *names, extra=None, **options):
    """extra: more fakes, beside the objects'."""
    for name in names:
        compare(ctx, well(module, name), name, extra=lambda layer: {**objects(layer), **(extra or {})}, **options)


@with_addresses
def check_vulkan_releases(ctx):
    same(ctx, buffers, "R_FreeStaticVertexBuffer", "R_DestroyDynamicBuffers", "R_DestroyParticleCloudBuffer", "sub_140202C80")
    same(ctx, rendercmds, "R_ShutdownRenderBuffers")
    same(ctx, query, "RB_FreeOcclusionQueries")
    same(ctx, misc, "sub_1402174A0")


@with_addresses
def check_vulkan_shader_releases(ctx):
    # shaders and layouts are kept: only the pointers go
    for name in ("sub_1401E6910", "sub_1401E6960", "sub_1401E69B0", "sub_1401E6A10"):
        released = lambda index, want, got, logs, layer: (logs[1] == [] and logs[2] == logs[3]) or None
        compare(ctx, well(material, name), name, extra=objects, special=released)


@with_addresses
def check_vulkan_images(ctx):
    same(ctx, image, "Image_Release", "Image_AssignDefaultTexture", "Image_UpdatePicmip", "R_ReleaseLostImage", "R_DelayLoadImage",
         drop=("dev.TestCooperativeLevel",))


@with_addresses
def check_vulkan_targets_end(ctx):
    same(ctx, device, "R_ShutdownRenderTargets")
    same(ctx, state, "R_ClearScreen")


@with_addresses
def check_vulkan_queries_and_fences(ctx):
    same(ctx, query, "RB_DrawOcclusionQueries")
    same(ctx, misc, "R_EndFencePending", "R_EndFenceBusy", "R_MarkDrawPending", "R_GenerateGlassVertsNeedsToWait")
    same(ctx, backend, "sub_1401B00F0", "sub_1401FBB40")
    same(ctx, device, "sub_1401E04D0", "sub_1401DF650")


@with_addresses
def check_vulkan_view_and_swap(ctx):
    same(ctx, draw3d, "RB_StandardDrawCommands")
    same(ctx, backend, "RB_SwapBuffers", drop=("Sleep",))  # B0040


@with_addresses
def check_vulkan_start_and_end(ctx):
    same(ctx, device, "R_BeginRegistration", drop=("dev.TestCooperativeLevel", "latency settings"),
         extra={"Vk_RegisterLatencyDvars": lambda mu: D.log_line(mu, "latency settings")})  # P0048

    def released(index, want, got, logs, layer):
        # Vulkan's windows have no swap chain to release: the first call, and the pointer
        want_log, got_log, want_writes, got_writes = logs
        extra = len(want_log) - len(got_log)
        assert extra in (0, 1) and want_log[extra:] == got_log, f"input {index}: {want_log[:4]} / {got_log[:4]}"
        apart = lambda writes: {a: v for a, v in writes.items() if not SWAP_CHAIN - 8 <= a < SWAP_CHAIN + 8}
        assert apart(want_writes) == apart(got_writes), f"input {index}: memory"
        return True
    same(ctx, device, "R_ReleaseForShutdownOrReset", special=released)

    def ended(index, want, got, logs, layer):
        # the renderer stops before its window goes, where Direct3D's device and IDirect3D9 went after it
        want_log, got_log, want_writes, got_writes = logs
        own = ["windowed", "idle", "forget draws", "stop"]
        com = [l for l in want_log if "Release" in l and not l.startswith("R_")]
        assert [l for l in want_log if l not in com] == [l for l in got_log if l not in own], f"input {index}: {want_log} / {got_log}"
        stopped = [l for l in got_log if l in own]
        with_device = any("dev" in l.lower() for l in com)
        assert stopped in ([], own[:1], own) and (stopped == own) == with_device, f"input {index}: {com} / {stopped}"
        if with_device and any("DestroyWindow" in l for l in got_log):
            assert got_log.index("stop") < next(i for i, l in enumerate(got_log) if "DestroyWindow" in l)
        apart = lambda writes: {a: v for a, v in writes.items() if not DX <= a < DX + 8 and not device.D3D9 <= a < device.D3D9 + 0x1000}  # dx.d3d9: none with Vulkan
        w, g = apart(want_writes), apart(got_writes)
        assert w == g, f"input {index}: memory {[(hex(a), w.get(a), g.get(a)) for a in sorted(set(w) | set(g)) if w.get(a) != g.get(a)][:20]} {want_log} {got_log}"
        return True
    same(ctx, device, "R_Shutdown", special=ended)


CHECKS = [check_vulkan_releases, check_vulkan_shader_releases, check_vulkan_images, check_vulkan_targets_end,
          check_vulkan_queries_and_fences, check_vulkan_view_and_swap, check_vulkan_start_and_end]
