"""The Vulkan versions of the frame's functions (enhanced/gfx_vk/engine: rb_backend.cpp, rb_state.cpp, rb_query.cpp, r_init.cpp,
r_video_convert.cpp) against the originals.

Each runs on the inputs its original is tested with (tests/differential). The engine layer they call is replaced here:
every call of it is passed on to the fake Direct3D device as the call it stands for, so both runs leave the same kind of
log. What the engine is left with (every global and structure, and the calls observed) must be the same, and so must the
log, but for the calls Vulkan has no use for, which each check names. That the engine layer does what Direct3D does is
the part of tests/vulkan/engine.
"""
import struct

import fake_d3d9 as D
import run as differential
import test_r_create as create
import test_r_image as image
import test_r_state as state
import test_r_video_convert as video
import test_rb_backend as backend
import test_rb_sky as sky
from harness import OBJECTS
from unicorn import x86_const as X

BUILDS = ["iw5mp_ship"]
REGS = (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9)
SLOT = {name: i for i, (name, _) in enumerate(D.METHODS)}
# These take nothing: what their fakes log is what a register happened to hold.
NO_ARGUMENTS = ("sub_1401BC8F0", "sub_1401F3630", "sub_1401F5560", "sub_1401FBB30", "sub_1401FBB40", "sub_1401B00F0",
                "sub_1401FBB80", "sub_1401E04D0")
SCENE = ("dev.BeginScene", "dev.EndScene")


def arg(mu, i):
    if i < 4:
        return mu.reg_read(REGS[i])
    return struct.unpack("<Q", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RSP) + 8 * (i + 1), 8)))[0]


def u32(value):
    return value & 0xFFFFFFFF


class Layer:
    """The engine layer's functions as hooks, each making its Direct3D call on the fake objects."""

    def __init__(self, ctx):
        self.ctx, self.m = ctx, ctx.m
        self.submits, self.odd_answers, self.written = 0, 0, []

    def com(self, mu, interface, slot, this, *args):
        """Calls a fake COM method as a program would: registers and stack, on a part of the stack of its own. An argument
        in bytes is passed by its address; None is an out pointer, whose value is returned beside the result."""
        saved = {r: mu.reg_read(r) for r in (*REGS, X.UC_X86_REG_RAX, X.UC_X86_REG_RSP)}
        base = (saved[X.UC_X86_REG_RSP] - 0x4000) & ~0xF
        data, values, out = base + 0x200, [this], None
        for a in args:
            if a is None:
                out, a = data, bytes(8)
            if isinstance(a, bytes):
                mu.mem_write(data, a)
                values.append(data)
                data += (len(a) + 15) & ~15
            else:
                values.append(a & 0xFFFFFFFFFFFFFFFF)
        for i, v in enumerate(values):
            if i < 4:
                mu.reg_write(REGS[i], v)
            else:
                mu.mem_write(base + 8 * (i + 1), struct.pack("<Q", v))
        mu.reg_write(X.UC_X86_REG_RSP, base)
        self.m._import_fns[f"{interface}#{slot}".lower()][0](mu)
        result = u32(mu.reg_read(X.UC_X86_REG_RAX))
        given = struct.unpack("<Q", bytes(mu.mem_read(out, 8)))[0] if out else None
        for r, v in saved.items():
            mu.reg_write(r, v)
        return result, given

    def device(self, mu, name, *args):
        return self.com(mu, "IDirect3DDevice9", SLOT[name], D.DEVICE, *args)

    def made(self, mu, name, *args):
        result, given = self.device(mu, name, *args)
        return 0 if result & 0x80000000 else given

    # ---- the hooks
    def set_color(self, mu):
        target = next(i for i in range(16) if struct.unpack("<Q", bytes(mu.mem_read(0x144760E08 + 32 * i, 8)))[0] == arg(mu, 1))
        size = struct.unpack("<II", bytes(mu.mem_read(0x144760E18 + 32 * target, 8)))
        if len({bytes(mu.mem_read(0x144760E08 + 32 * i, 8)) for i in range(16)}) == 16:
            assert (u32(arg(mu, 2)), u32(arg(mu, 3))) == size, "the target's size"
        self.device(mu, "SetRenderTarget", u32(arg(mu, 0)), arg(mu, 1))

    def set_viewport(self, mu):
        rect = struct.pack("<4I", *(u32(arg(mu, i)) for i in range(4)))
        self.device(mu, "SetViewport", rect + struct.pack("<II", u32(arg(mu, 4)), u32(arg(mu, 5))))

    def set_scissor(self, mu):
        x, y, w, h = (u32(arg(mu, i)) for i in range(4))
        self.device(mu, "SetScissorRect", struct.pack("<4I", x, y, u32(x + w), u32(y + h)))

    def stretch(self, mu):
        rects = [bytes(mu.mem_read(arg(mu, i), 16)) if arg(mu, i) else 0 for i in (1, 3)]
        return self.device(mu, "StretchRect", arg(mu, 0), rects[0], arg(mu, 2), rects[1], u32(arg(mu, 4)))[0] == 0

    def create_texture(self, mu):
        width, height, depth, levels, usage, pool, fmt, samples = struct.unpack("<8I", bytes(mu.mem_read(arg(mu, 0), 32)))
        assert (depth, levels) == (1, 1) and samples <= 1, (depth, levels, samples)
        if usage & 2:
            return self.made(mu, "CreateDepthStencilSurface", width, height, fmt, 0, 0, 0, None, 0)
        if fmt == 0x16:
            return self.made(mu, "CreateOffscreenPlainSurface", width, height, fmt, pool, None, 0)
        return self.made(mu, "CreateTexture", width, height, levels, usage, fmt, pool, None, 0)

    def write_texture(self, mu):
        face, level, x, y, z, width, height, depth = (u32(arg(mu, i)) for i in range(1, 9))
        texels, pitch = arg(mu, 9), u32(arg(mu, 10))
        assert (face, level, x, y, z, depth) == (0, 0, 0, 0, 0, 1) and pitch == width * 4
        self.written.append((width, height, bytes(mu.mem_read(texels, pitch * height))))
        return 1

    def get_data(self, mu):
        # the answer lands where the caller wants it
        saved = arg(mu, 1)
        self.com(mu, "IDirect3DQuery9", 7, arg(mu, 0), saved, u32(arg(mu, 2)), u32(arg(mu, 3)))
        answered = struct.unpack("<II", bytes(mu.mem_read(backend.QUERY + 8, 8)))
        answer = struct.unpack("<I", bytes(mu.mem_read(backend.QUERY + 0x14 + 4 * min(answered[0] - 1, answered[1] - 1), 4)))[0]
        self.odd_answers += answer not in (0, 1)
        return answer

    def submit(self, mu):
        self.submits += 1
        D.log_line(mu, "submit")

    def gamma(self, mu):
        index = struct.unpack("<I", bytes(mu.mem_read(0x144435C24, 4)))[0]
        self.device(mu, "SetGammaRamp", index, 0, bytes(mu.mem_read(arg(mu, 0), 0x600)))

    def geometry(self, mu):
        assert u32(arg(mu, 0)) == 0x60 and not arg(mu, 1) & 0xFF and not arg(mu, 2) & 0xFF
        return self.made(mu, "CreateVertexBuffer", 0x60, 0, 0, 1, None, 0)

    def lock_geometry(self, mu):
        return self.com(mu, "IDirect3DBuffer9", 11, arg(mu, 0), u32(arg(mu, 1)), u32(arg(mu, 2)), None, u32(arg(mu, 3)))[1]

    def hooks(self):
        void = {
            "VkTargets_SetColor": self.set_color, "VkTargets_SetViewport": self.set_viewport,
            "VkTargets_SetScissor": self.set_scissor, "VkRenderer_SetGammaRamp": self.gamma, "VkFrame_Submit": self.submit,
            "VkTargets_SetDepthStencil": lambda mu: self.device(mu, "SetDepthStencilSurface", arg(mu, 0)),
            "VkTargets_SetScissorTest": lambda mu: self.device(mu, "SetRenderState", 174, arg(mu, 0) & 0xFF),
            "VkState_SetTexture": lambda mu: self.device(mu, "SetTexture", u32(arg(mu, 0)), arg(mu, 1)),
            "VkTexture_Release": lambda mu: self.com(mu, "IDirect3DObject9", 2, arg(mu, 0)),
            "VkTexture_AddReference": lambda mu: self.com(mu, "IDirect3DObject9", 1, arg(mu, 0)),
            "VkQuery_Issue": lambda mu: self.com(mu, "IDirect3DQuery9", 6, arg(mu, 0), u32(arg(mu, 1))),
            "VkGeometryBuffer_Unlock": lambda mu: self.com(mu, "IDirect3DBuffer9", 12, arg(mu, 0)),
            "GfxVkPlatform_Free": lambda mu: None,
        }
        out = {name: (lambda f: lambda mu: (f(mu), None)[1])(f) for name, f in void.items()}
        out.update({
            "VkTexture_StretchRect": self.stretch, "VkTexture_Create": self.create_texture, "VkTexture_Write": self.write_texture,
            "VkQuery_GetData": self.get_data, "VkGeometryBuffer_Create": self.geometry,
            "VkGeometryBuffer_Lock": self.lock_geometry,
            "VkQuery_Create": lambda mu: self.made(mu, "CreateQuery", u32(arg(mu, 0)), None),
            "GfxVkPlatform_Alloc": lambda mu: OBJECTS + 0x1C0000,
        })
        return out


def log_of(result):
    """The run's log, from the bytes it left, and those bytes without it."""
    raw = bytearray(D.LOG_SIZE)
    kept = {}
    for address, value in result.items():
        if D.LOG <= address < D.LOG + D.LOG_SIZE:
            raw[address - D.LOG] = value if isinstance(value, int) else value[0]
        else:
            kept[address] = value
    return D.calls(bytes(raw)), kept


def compare(ctx, module, name, replacement=None, drop=(), extra=None, special=None):
    """Every input of the original's case; returns the layer. special(index, want, got, logs) replaces the comparison where
    it returns True."""
    build, m = ctx.build, ctx.m
    case = next(c for c in module.CASES if c["name"] == name)
    ctx.imports(case.get("imports") or {})
    layer = Layer(ctx)
    fakes = ctx.hooks(case.get("fakes"))
    enhanced_fakes = {**fakes, **ctx.hooks({**layer.hooks(), **(extra(layer) if extra else {})})}
    observe = ctx.hooks(case.get("observe"))
    kept_line = lambda line: line != "submit" and not any(line.startswith(d) for d in drop)
    used = 0
    for index, inp in enumerate(case["inputs"]):
        args, setup = (inp["args"], inp.get("setup")) if isinstance(inp, dict) else (inp, None)
        want = m.call(ctx.original_address(name), args, case["ret"], setup, fakes, observe)
        if isinstance(want[0], str) and want[0].startswith("fault"):
            continue
        layer.submits, layer.odd_answers, layer.written = 0, 0, []
        got = m.call(ctx.enhanced(replacement or f"Vk_{name}"), args, case["ret"], setup, enhanced_fakes, observe)
        assert not (isinstance(got[0], str) and got[0].startswith("fault")), f"input {index}: {got[0]}"
        used += 1
        (want_log, want_writes), (got_log, got_writes) = (log_of(ctx.canon.writes(r[2])) for r in (want, got))
        if special and special(index, want, got, (want_log, got_log, want_writes, got_writes), layer):
            continue
        want_lines, got_lines = ([l.split(" 0x")[0] if l.startswith(NO_ARGUMENTS) else l for l in log if kept_line(l)]
                                 for log in (want_log, got_log))
        assert want_lines == got_lines, (f"input {index}: the calls differ at #{differential.first_diff(want_lines, got_lines)}: "
                                         f"{want_lines[differential.first_diff(want_lines, got_lines):][:3]} / "
                                         f"{got_lines[differential.first_diff(want_lines, got_lines):][:3]}")
        assert differential.same(want[0], got[0]), f"input {index}: returned {got[0]}, not {want[0]}"
        assert want[1] == got[1], f"input {index}: the arguments' buffers"
        where = sorted(a for a in set(want_writes) | set(got_writes) if want_writes.get(a) != got_writes.get(a))
        assert not where, f"input {index}: memory differs at {[(hex(a), want_writes.get(a), got_writes.get(a)) for a in where[:6]]}"
        calls = [tuple(ctx.canon.code(x) if k == "q" and isinstance(x, int) else x
                       for k, x in zip("q" + observe.get(c[0], ""), c)) if isinstance(c[0], int) else c for c in got[3]]
        assert want[3] == calls, f"input {index}: the observed calls differ: {want[3][:4]} / {calls[:4]}"
    assert used, "no input could be used"
    return layer


def original_address(ctx, name):
    return next(iter(k for k in ctx.hooks({name: None}) if 0x140000000 <= k < 0x150000000), None)


def with_addresses(check):
    def run(ctx):
        ctx.original_address = lambda name: original_address(ctx, name)
        check(ctx)
    run.__name__ = check.__name__
    return run


@with_addresses
def check_vulkan_viewport_and_scissor(ctx):
    for name in ("R_HW_SetScissor", "R_HW_DisableScissor", "R_HW_EnableScissor2D", "R_HW_EnableScissor", "R_ChangeDepthRange",
                 "R_SetViewport", "sub_1401FF360"):
        compare(ctx, state, name)


@with_addresses
def check_vulkan_render_target(ctx):
    # sRGB writes off (render state 0xC2) is a word of the engine's own that the next draw reads
    compare(ctx, state, "R_SetRenderTarget", drop=("dev.SetRenderState 0xc2 ",))


@with_addresses
def check_vulkan_frame(ctx):
    compare(ctx, backend, "RB_BeginFrame", drop=SCENE)
    compare(ctx, backend, "sub_1401DE540", drop=SCENE)
    compare(ctx, backend, "RB_SwapTimeout")
    # the index buffer taken off is a word of the engine's own that the next draw reads
    compare(ctx, backend, "RB_CallExecuteRenderCommands", drop=(*SCENE, "dev.SetIndices 0x0"))


@with_addresses
def check_vulkan_render_command_frame(ctx):
    def submitted(index, want, got, logs, layer):
        # what no present ended is given to the GPU, once and last; a lost device had nothing recorded
        lost = not any("dev.BeginScene" in line for line in logs[0]) and "RB_SwapBuffers" not in logs[0]
        assert layer.submits <= 1 and (not layer.submits or logs[1][-1] == "submit"), f"input {index}: {logs[1][-3:]}"
        assert layer.submits or lost, f"input {index}: a frame was left open"
        return False
    compare(ctx, backend, "RB_RenderCommandFrame", drop=(*SCENE, "dev.SetIndices 0x0"), special=submitted)


@with_addresses
def check_vulkan_copies(ctx):
    compare(ctx, state, "sub_1401B0120")
    compare(ctx, backend, "RB_SaveScreenCmd")
    compare(ctx, backend, "RB_SetGammaRamp")


@with_addresses
def check_vulkan_stretch_raw(ctx):
    seen = []

    def picture(index, want, got, logs, layer):
        want_log, got_log, want_writes, got_writes = logs
        cols, rows = (int(v, 16) for v in want_log[0].split()[1:3])
        surface = lambda a: backend.RAW_SURFACE <= a < backend.RAW_SURFACE + 0x1000
        mine = lambda a: OBJECTS + 0x1C0000 <= a < OBJECTS + 0x1C1000
        assert {a: v for a, v in want_writes.items() if not surface(a)} == {a: v for a, v in got_writes.items() if not mine(a)}, \
            f"input {index}: memory"
        if not 0 < cols < 0x80000000 or not 0 < rows < 0x80000000:
            # Direct3D makes no surface without an area (the fake does), so nothing is drawn
            assert got_log == [], f"input {index}: {got_log}"
            return True
        keep = lambda log: [l for l in log if "ockRect" not in l]
        assert keep(want_log) == keep(got_log), f"input {index}: {want_log} / {got_log}"
        if len(want_log) > 1:
            pitch = next(p for p in (0, 4, 36) if (backend.RAW_SURFACE + cols * 4 + p in want_writes) or rows == 1) + cols * 4
            want_rows = b"".join(bytes(want_writes[backend.RAW_SURFACE + r * pitch + i][0] for i in range(cols * 4)) for r in range(rows))
            assert layer.written == [(cols, rows, want_rows)], f"input {index}: the picture"
            seen.append(index)
        return True
    compare(ctx, backend, "RB_StretchRawCmd", special=picture)
    assert len(seen) == 18, len(seen)  # three sizes, three pitches, two rectangles


@with_addresses
def check_vulkan_sun_samples(ctx):
    skipped = []

    def lost(index, want, got, logs, layer):
        if layer.odd_answers:  # Vulkan's queries never answer that the device is lost
            skipped.append(index)
        return layer.odd_answers
    compare(ctx, sky, "RB_CalcSunSpriteSamples", drop=SCENE, special=lost)
    assert len(skipped) == 12, len(skipped)


@with_addresses
def check_vulkan_create_for_init(ctx):
    compare(ctx, state, "sub_1401B7110")
    compare(ctx, create, "R_CreateForInitOrReset")


@with_addresses
def check_vulkan_shared_depth(ctx):
    failed = []

    def failure(index, want, got, logs, layer):
        want_log, got_log, want_writes, got_writes = logs
        if not any(l.startswith("Com_Error") for l in want_log):
            return False
        # fatal in both; the reason is Vulkan's, where the original asks for the HRESULT's name
        keep = lambda log: [l.split("surface:")[0] for l in log if "R_ErrorDescription" not in l]
        assert keep(want_log) == keep(got_log), f"input {index}: {want_log} / {got_log}"
        failed.append(index)
        return want_writes == got_writes or False
    compare(ctx, image, "R_InitFullscreenRenderTargetImage", special=failure)
    assert failed


@with_addresses
def check_vulkan_video(ctx):
    G = {"shader": lambda layer: lambda mu: layer.made(mu, "CreateVertexShader" if arg(mu, 0) == 0x14049DE30
                                                       else "CreatePixelShader", arg(mu, 0), None)}

    def resources(layer):
        # the shaders and the layout are made by the renderer's own functions, which the original's calls stand for
        return {"GfxVkShader_FromSm3": G["shader"](layer), "GfxVkD3d9_VertexLayout": lambda mu: 1,
                "GfxVkVertexLayout_Create": lambda mu: 0xC0DE}

    def made(index, want, got, logs, layer):
        want_log, got_log, want_writes, got_writes = logs
        # what it made them of is compared; where it keeps them (its last four pointers, two of them boxes) isn't
        ignore = lambda log: [l for l in log if "CreateVertexDeclaration" not in l]
        assert ignore(want_log) == ignore(got_log), f"input {index}: {want_log} / {got_log}"
        own = lambda a: video.STATE + 0x40 <= a < video.STATE + 0x50 or video.STATE + 0x58 <= a < video.STATE + 0x60 \
            or OBJECTS + 0x1C0000 <= a < OBJECTS + 0x1C1000
        assert {a: v for a, v in want_writes.items() if not own(a)} == {a: v for a, v in got_writes.items() if not own(a)}, index
        return True
    compare(ctx, video, "sub_14021C3D0", extra=resources, special=made)

    used = []

    def converting(layer):
        def read_back(mu):
            pitch = u32(arg(mu, 2))
            width = struct.unpack("<i", bytes(mu.mem_read(video.STATE + 4, 4)))[0]
            assert pitch == u32(width * 4) and arg(mu, 1) == video.PIXELS
            D.log_line(mu, "read back")
            return 1
        # no command buffer: the draw is left out, which tests/vulkan/engine/test_video.cpp has
        return {"VkCommands": lambda mu: 0, "GfxVkD3d9_States": lambda mu: 0, "GfxVkD3d9_Sampler": lambda mu: 0,
                "VkTexture_ReadBack": read_back}

    def converted(index, want, got, logs, layer):
        want_log, got_log, want_writes, got_writes = logs
        first = next(l for l in want_log if "StretchRect" in l).split()
        now = next(l for l in got_log if "StretchRect" in l).split()
        assert first[1:3] == now[1:3] and first[4:] == now[4:], f"input {index}: {first} / {now}"
        assert sum(l == "read back" for l in got_log) == 1
        # R_InitCmdBufState runs in both, last: its calls are the end of both logs
        reset = next(i for i, l in enumerate(got_log) if l == "read back") + 1
        assert got_log[reset:] and want_log[-len(got_log[reset:]):] == got_log[reset:], f"input {index}: the reset"
        assert want_writes == got_writes, f"input {index}: the planes or the state"
        used.append(index)
        return True

    # the read back texture's texels on the CPU are where the fake surface's lock points; rows with a gap are B0035's
    offset = shadow_offset(ctx)
    case = next(c for c in video.CASES if c["name"] == "sub_14021BF30")

    def with_shadow(setup):
        def run(w):
            setup(w)
            readback = struct.unpack("<Q", bytes(w.m.mu.mem_read(video.STATE + 0x38, 8)))[0]
            w.write(readback + offset, struct.pack("<Q", video.PIXELS))
        return run
    inputs = [{"args": [], "setup": with_shadow(i["setup"])} for i in case["inputs"]]
    module = type("M", (), {"CASES": [{**case, "inputs": inputs}]})
    compare(ctx, module, "sub_14021BF30", extra=converting, special=converted)
    assert len(used) == len(inputs), len(used)


def shadow_offset(ctx):
    """Where VkTexture::shadow lies: the address the conversion hands to the read back, found by an address in each word."""
    m, found = ctx.m, []
    case = next(c for c in video.CASES if c["name"] == "sub_14021BF30")
    base = OBJECTS + 0x1D0000

    def setup(w):
        case["inputs"][0]["setup"](w)
        w.write(video.STATE + 0x38, struct.pack("<Q", base))
        w.write(base, struct.pack("<256Q", *(base + 0x1000 + i for i in range(256))))
    layer = Layer(ctx)
    hooks = {**layer.hooks(), "VkCommands": lambda mu: 0, "GfxVkD3d9_States": lambda mu: 0, "GfxVkD3d9_Sampler": lambda mu: 0,
             "VkTexture_ReadBack": lambda mu: found.append(arg(mu, 1)) or 1}
    m.call(ctx.enhanced("Vk_sub_14021BF30"), [], "void", setup, ctx.hooks(hooks), {})
    return (found[0] - base - 0x1000) * 8


CHECKS = [check_vulkan_viewport_and_scissor, check_vulkan_render_target, check_vulkan_frame, check_vulkan_render_command_frame,
          check_vulkan_copies, check_vulkan_stretch_raw, check_vulkan_sun_samples, check_vulkan_create_for_init,
          check_vulkan_shared_depth, check_vulkan_video]
