"""The Vulkan versions of the functions that set state and draw (enhanced/gfx_vk/engine/vk_state.cpp, vk_shade.cpp,
vk_material.cpp, vk_surfaces.cpp) against the originals, on the inputs of the originals' own tests (tests/differential).

The originals run on fake_d3d9's device, which logs what it is given. Then the exe's functions are pointed at their Vulkan
versions as the game does it (install.cpp's jump), so they call each other's, and run on the same inputs with the drawing
layer (engine.h: VkConstants_*, VkState_*, VkDraw_*, VkShader_Create, VkLayout_Create) replaced by hooks that log. Every
engine structure and global must end up the same, and every draw must find the same in force:

- what the drawing layer is told (constants, textures, samplers, the depth bias) must be what the device was told;
- what it reads from the engine's cache at the draw (streams, index buffer, vertex declaration, shaders) must be what the
  device had been given by then.

The render states a state word stands for are test_vulkan_state.py's part.
"""
import struct

import fake_d3d9 as D
import run as differential
import symbols
from unicorn import x86_const as X

ARGS = (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9)
SOURCES = ("vk_state.cpp", "vk_shade.cpp", "vk_material.cpp", "vk_surfaces.cpp")
# the device's calls that only repeat what the engine's cache says, with where GfxCmdBufState has it
CACHED = {"SetIndices": (0x118, 0), "SetVertexDeclaration": (0x158, 0), "SetVertexShader": (0xBB0, 8), "SetPixelShader": (0xBA8, 8)}
SAMPLER_FIELDS = {6: (8, 0xF), 5: (12, 0xF), 10: (0, 0xFF), 7: (16, 0xF), 1: (20, 3), 2: (22, 3), 3: (24, 3), 11: (26, 1)}
MIP_BIAS, DEPTH_BIAS, SLOPE_BIAS = 8, 195, 175


def redirects():
    rows = [l.split("\t") for l in (symbols.ROOT / "records" / "vulkan.tsv").read_text().splitlines()[1:]]
    return {r[1]: (int(r[0], 16), r[2]) for r in rows if r[2] not in ("", "-")}


def mine(ctx):
    """The replacements this test covers: those defined in SOURCES."""
    text = "".join((symbols.ROOT / "enhanced" / "gfx_vk" / "engine" / s).read_text() for s in SOURCES)
    return [(name, va) for name, (va, vk) in redirects().items() if f" {vk}(" in text]


def quad(mu, va):
    return struct.unpack("<Q", bytes(mu.mem_read(va, 8)))[0]


def drawn_with(mu, prim):
    """What a draw reads from the engine's cache: the two streams, index buffer, declaration, shaders' objects."""
    state = prim - 0x110
    out = []
    for i in range(2):
        stride, vb, offset = struct.unpack("<I4xQI", bytes(mu.mem_read(prim + 0x18 + 0x18 * i, 20)))
        out.append(f"{vb & 0xFFFFFFFF:x},{offset:x},{stride:x}")
    for name, (at, inner) in CACHED.items():
        va = quad(mu, state + at)
        if inner and va > 0xFFFFFFFF or inner and 0 < va < 0xFFFFFFFF:
            va = quad(mu, va + inner)
        out.append(f"{va & 0xFFFFFFFF:x}")
    return "cache=" + ";".join(out)


def layer_hooks(ctx, fails):
    """The drawing layer's functions, logging as fake_d3d9 logs the device's calls. fails: nothing can be created."""
    handed = [0]

    def created():
        if fails:
            return 0
        handed[0] += 1
        return D.OBJECTS_AT + 0x40 * (handed[0] - 1)

    def arg(mu, i):
        return mu.reg_read(ARGS[i]) if i < 4 else quad(mu, mu.reg_read(X.UC_X86_REG_RSP) + 8 * (i + 1))

    def xmm(mu, register):
        return mu.reg_read(register) & 0xFFFFFFFF

    def constants(mu):
        count = arg(mu, 3) & 0xFFFFFFFF
        words = struct.unpack(f"<{count * 4}I", bytes(mu.mem_read(arg(mu, 2), count * 16)))
        stage = ("Vertex", "Pixel")[arg(mu, 0) & 0xFFFFFFFF]
        D.log_line(mu, f"dev.Set{stage}ShaderConstantF {arg(mu, 1) & 0xFFFFFFFF:#x} 0 {count:#x} [" + " ".join(f"{w:#x}" for w in words) + "]")

    def matrix(mu):
        count = arg(mu, 2) & 0xFFFFFFFF
        words = struct.unpack(f"<{count * 4}I", bytes(mu.mem_read(arg(mu, 1), count * 16)))
        assert arg(mu, 3) & 0xFFFFFFFF == 0, "a matrix for the late latch while no scene is latched"
        D.log_line(mu, f"dev.SetVertexShaderConstantF {arg(mu, 0) & 0xFFFFFFFF:#x} 0 {count:#x} [" + " ".join(f"{w:#x}" for w in words) + "]")

    models = {}

    def models_begin(mu):  # each model as the draw it stands for; tests/vulkan/engine/test_draw.cpp has the rest
        assert not models, "models in models"
        models.update(prim=arg(mu, 0), draw=f"{arg(mu, 1) & 0xFFFFFFFF:#x} {arg(mu, 2) & 0xFFFFFFFF:#x}", left=arg(mu, 3) & 0xFFFFFFFF)

    def model(mu):
        models["left"] -= 1
        D.log_line(mu, f"dev.DrawIndexedPrimitive {models['draw']} {drawn_with(mu, models['prim'])}")

    def models_end(mu):
        assert models["left"] == 0, f"{models['left']} models fewer than said"
        models.clear()

    def draw_up(mu):
        kind, count, vertices, stride = arg(mu, 1) & 0xFF, arg(mu, 2) & 0xFFFFFFFF, arg(mu, 3), arg(mu, 4) & 0xFFFFFFFF
        raw = bytes(mu.mem_read(vertices, D._vertex_count(kind, count) * stride)).hex()
        D.log_line(mu, f"dev.DrawPrimitiveUP {kind:#x} {count:#x} [{raw}] {stride:#x} {drawn_with(mu, arg(mu, 0))}")

    def layout(mu):
        elements, where = [], arg(mu, 0)
        while not elements or elements[-1][:4] != "ff00":
            elements.append(bytes(mu.mem_read(where + 8 * len(elements), 8)).hex())
        D.log_line(mu, "dev.CreateVertexDeclaration [" + " ".join(elements) + "] &out")
        return created()

    def shader(mu):
        stage = ("Vertex", "Pixel")[arg(mu, 0) & 0xFFFFFFFF]
        assert arg(mu, 2) & 0xFFFFFFFF == 0x40, "the program's size in tokens"
        D.log_line(mu, f"dev.Create{stage}Shader {arg(mu, 1) & 0xFFFFFFFF:#x} &out")
        return created()

    spec = {
        "VkConstants_Set": constants, "VkConstants_SetMatrix": matrix,
        "VkState_SetTexture": lambda mu: D.log_line(mu, f"dev.SetTexture {arg(mu, 0) & 0xFFFFFFFF:#x} {arg(mu, 1) & 0xFFFFFFFF:#x}"),
        "VkState_SetSampler": lambda mu: D.log_line(mu, f"dev.Sampler {arg(mu, 0) & 0xFFFFFFFF:#x} {arg(mu, 1) & 0xFFFFFFFF:#x}"),
        "VkState_SetMipBias": lambda mu: D.log_line(mu, f"dev.MipBias {xmm(mu, X.UC_X86_REG_XMM0):#x}"),
        "VkState_SetDepthBias": lambda mu: D.log_line(
            mu, f"dev.DepthBias {xmm(mu, X.UC_X86_REG_XMM0):#x} {xmm(mu, X.UC_X86_REG_XMM1):#x}"),
        "VkDraw_Indexed": lambda mu: D.log_line(
            mu, f"dev.DrawIndexedPrimitive {arg(mu, 1) & 0xFFFFFFFF:#x} {arg(mu, 2) & 0xFFFFFFFF:#x} {drawn_with(mu, arg(mu, 0))}"),
        "VkDraw_ModelsBegin": models_begin, "VkDraw_Model": model, "VkDraw_ModelsEnd": models_end,
        "VkDraw_Up": draw_up, "VkLayout_Create": layout, "VkShader_Create": shader}
    return {ctx.enhanced(name): fn for name, fn in spec.items()}


def told(lines, vulkan):
    """The log as events (draws, viewports, the test's own fakes), each with what the device had been told by then:
    [(event, state)], the last with the event None. State: {("constant", stage, register): words, ("texture", sampler): t,
    ("sampler", sampler, D3DSAMP): v, ("bias", D3DRS): v, ("cached", what): v}."""
    state, out, mip_bias = {}, [], None
    for line in lines:
        name, *args = line.split(" ")
        name = name.removeprefix("dev.") if name.startswith("dev.") else None
        if name in ("SetVertexShaderConstantF", "SetPixelShaderConstantF"):
            words = [int(w.strip("[]"), 16) for w in args[3:] if w.strip("[]")]
            for i in range(int(args[2], 16)):
                state["constant", name[3], int(args[0], 16) + i] = tuple(words[4 * i:4 * i + 4])
        elif name == "SetTexture":
            state["texture", int(args[0], 16)] = int(args[1], 16)
        elif name == "SetSamplerState":
            state["sampler", int(args[0], 16), int(args[1], 16)] = int(args[2], 16)
        elif name == "Sampler":
            word = int(args[1], 16)
            for kind, (shift, mask) in SAMPLER_FIELDS.items():
                state["sampler", int(args[0], 16), kind] = word >> shift & mask
            state["sampler", int(args[0], 16), MIP_BIAS] = mip_bias
        elif name == "MipBias":
            mip_bias = int(args[0], 16)
        elif name == "DepthBias":
            state["bias", DEPTH_BIAS], state["bias", SLOPE_BIAS] = int(args[0], 16), int(args[1], 16)
        elif name == "SetRenderState":
            if int(args[0], 16) in (DEPTH_BIAS, SLOPE_BIAS):
                state["bias", int(args[0], 16)] = int(args[1], 16)
        elif name == "SetStreamSource":
            state["cached", f"stream {int(args[0], 16)}"] = ",".join(f"{int(a, 16):x}" for a in args[1:])
        elif name in CACHED:
            state["cached", name] = f"{int(args[0], 16):x}"
        else:
            now = dict(state)
            if vulkan and " cache=" in line:
                line, cache = line.split(" cache=")
                for key, value in zip(("stream 0", "stream 1", *CACHED), cache.split(";")):
                    now["cached", key] = value
            elif name == "DrawIndexedPrimitive":  # (triangles, no base vertex, 0, vertex count, first index, triangles)
                assert args[:3] == ["0x4", "0x0", "0x0"], line
                line = f"dev.DrawIndexedPrimitive {args[4]} {args[5]}"
            out.append((line, now))
    return out + [(None, state)]


def compare(name, index, want, got):
    where = f"{name} input {index}"
    assert [e for e, _ in want] == [e for e, _ in got], \
        f"{where}: events differ:\n  Direct3D: {[e and e[:200] for e, _ in want][:12]}\n  Vulkan:   {[e and e[:200] for e, _ in got][:12]}"
    for (event, w), (_, g) in zip(want, got):
        at = f"{where}, at {event[:80] if event else 'the end'}"
        for key, value in w.items():
            if key[0] == "cached" and event is None:
                continue  # the cache itself is compared with the original's
            if key[0] == "cached" and not event.startswith("dev.Draw"):
                continue
            assert g.get(key) == value, f"{at}: {key} is {g.get(key)}, Direct3D has {value}"
        extra = [k for k in g if k not in w and k[0] in ("constant", "texture", "bias")
                 and k != ("bias", SLOPE_BIAS)]  # with no slope scaled bias on the device, Direct3D isn't told: it is 0
        assert not extra, f"{at}: Direct3D wasn't told {extra[:4]}"
        if ("bias", SLOPE_BIAS) not in w:
            assert not g.get(("bias", SLOPE_BIAS)), f"{at}: a slope scaled bias of {g['bias', SLOPE_BIAS]:#x}"


def run_one(ctx, va, case, inp, fakes, observe):
    args, setup = (inp["args"], inp.get("setup")) if isinstance(inp, dict) else (inp, None)
    log = []

    def with_log(w):
        ctx.m.mu.mem_write(D.LOG, bytes(4))
        if setup:
            setup(w)
    result = ctx.m.call(va, args, case["ret"], with_log, fakes, observe)
    if not str(result[0]).startswith("fault"):
        raw = bytes(ctx.m.mu.mem_read(D.LOG, D.LOG_SIZE)) if D.LOG not in result[2] else after_log(ctx, result[2])
        log = D.calls(raw)
    return result, log


def after_log(ctx, writes):
    raw = bytearray(D.LOG_SIZE)
    for a, b in writes.items():
        if D.LOG <= a < D.LOG + D.LOG_SIZE:
            raw[a - D.LOG] = b[0]
    return bytes(raw)


def outside_log(writes):
    return {a: b for a, b in writes.items() if not D.LOG <= a < D.LOG + D.LOG_SIZE}


def chosen(inputs):
    """At most 40 of a function's inputs, spread over all of them (the original's own test runs every one)."""
    step = -(-len(inputs) // 40)
    return inputs[::step]


def check_draw_functions(ctx):
    cases, table = differential.load_cases(), mine(ctx)
    assert len(table) == 46, f"{len(table)} replacements found in {SOURCES}"
    warm_up = next((name, va) for name, va in table if name == "sub_1401BC4A0")
    table.remove(warm_up)
    originals, inputs, draws = {}, 0, 0
    for name, va in table:
        case = cases[name]
        fakes, observe = ctx.hooks(case.get("fakes")), ctx.hooks(case.get("observe"))
        ctx.imports(case.get("imports") or {})
        originals[name] = [run_one(ctx, va, case, inp, fakes, observe) for inp in chosen(case["inputs"])]
    # as the game does it (install.cpp), for the functions of these files: the others' own tests cover theirs
    before = {va: bytes(ctx.m.mu.mem_read(va, 14)) for _, va in table}
    try:
        for name, va in table:
            vk = redirects()[name][1]
            ctx.m.patch_code(va, b"\xFF\x25\0\0\0\0" + struct.pack("<Q", ctx.recon.exports[vk]))
        for name, va in table:
            case = cases[name]
            fakes, observe = ctx.hooks(case.get("fakes")), ctx.hooks(case.get("observe"))
            for index, inp in enumerate(chosen(case["inputs"])):
                want, want_log = originals[name][index]
                if str(want[0]).startswith("fault"):
                    continue
                creates = any(".Create" in line for line in want_log)
                fails = creates and not any(D.OBJECTS_AT <= v < D.OBJECTS_AT + 0x4000 for v in pointers(want[2]))
                got, got_log = run_one(ctx, va, case, inp, {**fakes, **layer_hooks(ctx, fails)}, observe)
                assert got[0] == want[0] and got[1] == want[1], f"{name} input {index}: {got[0]}, the original {want[0]}"
                w, g = outside_log(want[2]), outside_log(got[2])
                if fails and "Shader" in name or fails and name in ("sub_1401E6AC0", "sub_1401E6BE0"):
                    # Direct3D left the pointer alone, and the original drew with whatever it was
                    assert g and not any(b"".join(g.values())[:8]), f"{name}: a shader that couldn't be made"
                else:
                    diff = sorted(a for a in set(w) | set(g) if w.get(a) != g.get(a))
                    assert not diff, (f"{name} input {index}: the engine's state differs at "
                                      f"{[(hex(a), w.get(a), g.get(a)) for a in diff[:6]]} (address, original, Vulkan)")
                compare(name, index, told(want_log, False), told(got_log, True))
                inputs += 1
                draws += sum("Draw" in line for line in got_log)
        # the warm-up, whose original draws with every pass and says how many: nothing drawn, nothing told, and 0 (P0047)
        case = cases[warm_up[0]]
        fakes, observe = ctx.hooks(case.get("fakes")), ctx.hooks(case.get("observe"))
        for inp in chosen(case["inputs"]):
            got, got_log = run_one(ctx, ctx.recon.exports["Vk_sub_1401BC4A0"], case, inp, {**fakes, **layer_hooks(ctx, False)},
                                   observe)
            assert got[0] == 0 and not got_log, f"the warm-up: {got[0]}, {got_log[:3]}"
    finally:
        for va, code in before.items():
            ctx.m.patch_code(va, code)
    print(f"     {len(table)} functions, {inputs} inputs, {draws} draws")


def pointers(writes):
    return [struct.unpack("<Q", b"".join(writes[a + i] for i in range(8)))[0] for a in writes if not a & 7]


def check_vertex_types(ctx):
    """Every element the game's vertex types and declarations can hold has a Vulkan form (GfxVkD3d9_VertexLayout refuses
    what it doesn't know, which would end the game as its first zone loads)."""
    data = {symbols.scoped_name(s): va for s, (va, kind) in symbols.table(ctx.build).items() if kind != "function"}
    m, elements_at, out_at = ctx.m, D.OBJECTS + 0x1000, D.OBJECTS + 0x2000
    sources = bytes(m.mu.mem_read(data["s_streamSourceInfo"], 16 * 9 * 3))
    dests = bytes(m.mu.mem_read(data["s_streamDestInfo"], 14 * 2))
    kinds = {sources[i:i + 3] for i in range(0, len(sources), 3) if sources[i] != 0xFF}
    usages = {dests[i:i + 2] for i in range(0, len(dests), 2)}
    for stream, offset, kind in kinds:
        for usage, index in usages:
            raw = struct.pack("<HHBBBB", stream, offset, kind, 0, usage, index) + struct.pack("<HHBBBB", 0xFF, 0, 17, 0, 0, 0)
            result = m.call(ctx.enhanced("GfxVkD3d9_VertexLayout"), [elements_at, out_at], "bool", lambda w: w.write(elements_at, raw),
                            {ctx.enhanced("GfxVk_SetError"): lambda mu: None})
            assert result[0] == 1, f"type {kind} on stream {stream} as usage {usage}, {index}: {result[0]}"
    print(f"     {len(kinds)} elements of vertex types, {len(usages)} semantics")


BUILDS = ["iw5mp_ship"]
CHECKS = [check_draw_functions, check_vertex_types]
