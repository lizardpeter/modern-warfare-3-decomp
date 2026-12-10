"""gfx_d3d/r_shade.cpp: R_SetPassPixelShaderStableArguments (Store 1401FBD00) and R_SetupPassCriticalPixelShaderArgs
(1401FC960), the stable pixel shader constants of a material pass, and R_SetPixelShader (1401FC430) and
R_SetVertexShader (1401FC6E0).

The device is fake_d3d9's, which logs the values of the registers each SetPixelShaderConstantF sets. The command
buffer state is in OBJECTS, so its pixel constant cache (+0x390) is compared; the source state, material, constants
and argument lists are in scratch. Argument lists run through every mix of the vertex types skipped first, code
constants (with the cache already holding the constant, holding an older version, or something else), material
constants found by name hash in table order, and literals, cut off at every count.
"""
import random
import struct

import fake_d3d9 as D

rng = random.Random(51)
STATE = D.OBJECTS + 0x180000
CONTEXT = D.OBJECTS + 0x1E0000
ARGS = D.OBJECTS + 0x1C0000  # the argument list, at a fixed address a case can pass
SOURCE_SIZE = 0x1700
HASHES = [0x1000 + 17 * i for i in range(6)]


def floats(n):
    return struct.pack(f"<{n}f", *(rng.uniform(-100, 100) for _ in range(n)))


def make_setup(spec, cache):
    """spec: [(type, dest, payload)], payload a code constant (index, firstRow, rowCount) or a name hash; cache:
    {dest: value} for the state's pixel constant cache, "current"/"stale" meaning that code constant's routing."""
    versions = [rng.randrange(1, 0x10000) for _ in range(0x52)]
    consts = floats(0x52 * 4)
    table = b"".join(struct.pack("<I", h) + bytes(12) + floats(4) for h in HASHES)
    literals = [floats(4) for _ in spec]

    def run(w):
        D.make_device(w)
        source = bytearray(SOURCE_SIZE)
        source[0xE00:0xE00 + len(consts)] = consts
        struct.pack_into("<82H", source, 0x163C, *versions)
        source_va = w.alloc(bytes(source))
        material = w.alloc(bytes(0x70) + struct.pack("<Q", w.alloc(table)))
        args = b""
        for (type_, dest, payload), literal in zip(spec, literals):
            if type_ == 8:
                u = struct.pack("<Q", w.alloc(literal))
            elif type_ == 6:
                index, first, rows = payload
                u = struct.pack("<HBB", index, first, rows) + bytes(4)
            else:
                u = struct.pack("<Q", payload)
            args += struct.pack("<HH", type_, dest) + bytes(4) + u
        w.write(ARGS, args + bytes(16))
        args_va = ARGS
        pass_ = w.alloc(bytes(0x18) + bytes([0, 0, len(spec)]) + bytes(5) + struct.pack("<Q", args_va))
        state = bytearray(0xBB0)
        struct.pack_into("<Q", state, 0x110, D.DEVICE)
        struct.pack_into("<Q", state, 0x160, material)
        struct.pack_into("<Q", state, 0x178, pass_)
        for dest, value in cache.items():
            if value == "current":
                index, first, rows = next(p for t, d, p in spec if t == 6 and d == dest)
                value = versions[index] << 32 | index | first << 16 | rows << 24
            elif value == "stale":
                index, first, rows = next(p for t, d, p in spec if t == 6 and d == dest)
                value = (versions[index] ^ 1) << 32 | index | first << 16 | rows << 24
            struct.pack_into("<Q", state, 0x390 + 8 * dest, value)
        w.write(STATE, bytes(state))
        w.write(CONTEXT, struct.pack("<QQ", source_va, STATE))
    return run


def random_spec():
    spec = []
    for _ in range(rng.randrange(0, 4)):
        spec.append((rng.randrange(6), rng.randrange(64), 0))
    for _ in range(rng.randrange(0, 5)):
        spec.append((6, rng.randrange(224), (rng.randrange(0x52 - 4), rng.randrange(4), rng.randrange(1, 5))))
    picks = sorted(rng.sample(range(len(HASHES)), rng.randrange(0, 4)))
    spec += [(7, rng.randrange(224), HASHES[i]) for i in picks]
    spec += [(8, rng.randrange(224), 0) for _ in range(rng.randrange(0, 4))]
    return spec or [(8, 3, 0)]


def cases():
    out = []
    for _ in range(80):
        spec = random_spec()
        cache = {}
        for t, d, p in spec:
            if t == 6:
                cache[d] = rng.choice(("current", "stale", 0, 0xFFFFFFFFFFFFFFFF))
        out.append((spec, cache))
    out.append(([(6, 5, (3, 0, 2)), (6, 6, (3, 0, 2))], {5: "current", 6: "current"}))
    return out


def stable_inputs():
    out = []
    for spec, cache in cases():
        for count in sorted({1, len(spec)} | {rng.randrange(1, len(spec) + 1)}):
            setup = make_setup(spec, cache)
            out.append({"args": [CONTEXT, count, ARGS], "setup": setup})
    return out


def critical_inputs():
    return [{"args": [CONTEXT], "setup": make_setup(spec, cache)} for spec, cache in cases()]


CASES = [
    {"name": "R_SetPassPixelShaderStableArguments", "ret": "void", "builds": ["iw5mp_ship"], "inputs": stable_inputs()},
    {"name": "R_SetupPassCriticalPixelShaderArgs", "ret": "void", "builds": ["iw5mp_ship"], "inputs": critical_inputs()},
]


SHADERS = D.OBJECTS + 0x1D0000


def shader_setup(cached_ps, cached_vs):
    def run(w):
        D.make_device(w)
        w.write(SHADERS, struct.pack("<QQQQ", 0, 0x5A5A0000, 0, 0x7B7B0000))
        state = bytearray(0xBB8)
        struct.pack_into("<Q", state, 0x110, D.DEVICE)
        struct.pack_into("<QQ", state, 0xBA8, cached_ps, cached_vs)
        w.write(STATE, bytes(state))
    return run


CASES += [
    {"name": "R_SetPixelShader", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [STATE, ps], "setup": shader_setup(cached, 0)}
                for ps in (0, SHADERS) for cached in (0, SHADERS, SHADERS + 16)]},
    {"name": "R_SetVertexShader", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [STATE, vs], "setup": shader_setup(0, cached)}
                for vs in (SHADERS, SHADERS + 16) for cached in (0, SHADERS, SHADERS + 16)]},
]


# sub_1401BC4A0, the shader warm-up: techniques in OBJECTS-free scratch, the static context's state (gfxCmdBufState)
# compared, the three placeholder images given distinct addresses.
WARM_STATE = 0x144191090
IMAGES = {0x144431A90: D.OBJECTS + 0x1D0000, 0x144431A98: D.OBJECTS + 0x1D0100, 0x144431AA0: D.OBJECTS + 0x1D0200}
TECHNIQUE = D.OBJECTS + 0x1C0000
NAMES = [b"lm_foo", b"lp_bar", b"lprobe_x", b"effect_y", b"wc_l_sm", b"lm", b"lprobe", b"", b"LM_caps"]


def warm_setup(name, passes):
    """passes: [(decl types present, [(arg type, dest, code sampler)])]."""
    def run(w):
        D.make_device(w)
        w.write(DECODE_TABLE, bytes(range(128)))
        for va, image in IMAGES.items():
            w.write(image, struct.pack("<Q", image ^ 0x5000000) + bytes([0, 0, 0, image & 1]) + bytes(4))
            w.write(va, struct.pack("<Q", image))
        state = bytearray(0xBB8)
        struct.pack_into("<Q", state, 0x110, D.DEVICE)
        w.write(WARM_STATE, bytes(state))
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))  # dx.device: the draws go there
        name_va = w.alloc(name + b"\0")
        body = b""
        for p, (types, args) in enumerate(passes):
            decl = bytearray(0xB0)
            for t in types:
                struct.pack_into("<Q", decl, 0x30 + 8 * t, 0xDEC10000 + 0x100 * p + t)
            decl_va = w.alloc(bytes(decl))
            vs = w.alloc(struct.pack("<QQ", 0, 0x5A000000 + p))
            ps = w.alloc(struct.pack("<QQ", 0, 0x7B000000 + p))
            arg_bytes = b"".join(struct.pack("<HH4xQ", t, d, c) for t, d, c in args)
            args_va = w.alloc(arg_bytes + bytes(16))
            n = len(args)
            body += struct.pack("<QQQ", decl_va, vs, ps) + bytes([n // 3, n // 3, n - 2 * (n // 3)]) + bytes(5) \
                + struct.pack("<Q", args_va)
        w.write(TECHNIQUE, struct.pack("<QHH4x", name_va, 0, len(passes)) + body)
    return run


DECODE_TABLE = 0x1447FF770


def warm_inputs():
    out = []
    for name in NAMES:
        for tech_type in (0, 24, 25, 40, 41, -1):
            passes = []
            for _ in range(rng.randrange(1, 4)):
                types = sorted(rng.sample((0, 1, 2, 15), rng.randrange(0, 5)))
                args = []
                for _ in range(rng.randrange(0, 7)):  # real ranges: 4 vertex samplers, 16 pixel samplers
                    t = rng.choice((0, 2, 3, 4, 5, 6, 8))
                    args.append((t, rng.randrange(4 if t == 2 else 16), rng.choice((0, 3, 26, 7))))
                passes.append((types, args))
            out.append({"args": [TECHNIQUE, tech_type], "setup": warm_setup(name, passes)})
    return out


CASES += [{"name": "sub_1401BC4A0", "ret": "uint", "builds": ["iw5mp_ship"], "inputs": warm_inputs()}]


# The vertex side: R_SetVertexShaderConstantFromCode (1401FC720), R_SetPassVertexShaderStableArguments (1401FC290),
# R_SetupPassPerPrimArgs (1401FC9F0), R_SetPassShaderObjectArguments (1401FBEA0), R_GetTextureFromCode (1401FFCE0)
# and R_TextureFromCodeError (140201260). R_GetCodeMatrix is a fake that logs its arguments and returns rows at
# MATRIX_ROWS (filled per case); Com_Error is a fake that logs its arguments.
from unicorn import x86_const as UX

MATRIX_ROWS = D.OBJECTS + 0x1A0000
SOURCE = D.OBJECTS + 0x1B0000
CODE_IMAGES = D.OBJECTS + 0x1D8000


def fake_code_matrix(mu):
    index, row = mu.reg_read(UX.UC_X86_REG_RDX) & 0xFFFFFFFF, mu.reg_read(UX.UC_X86_REG_R8) & 0xFFFFFFFF
    D.log_line(mu, f"R_GetCodeMatrix {index:#x} {row:#x}")
    return MATRIX_ROWS + (((index - 0x54) & 0x3F) * 4 + (row & 3)) * 0x10


def fake_com_error(mu):
    """Logs the error code, the format and the first argument (a string for formats starting '%s' or with "'%s'")."""
    fmt = bytes(mu.mem_read(mu.reg_read(UX.UC_X86_REG_RDX), 96)).split(b"\0")[0].decode("latin1")
    first = mu.reg_read(UX.UC_X86_REG_R8)
    shown = (bytes(mu.mem_read(first, 16)).split(b"\0")[0].decode("latin1") if "'%s'" in fmt else f"{first:#x}")
    D.log_line(mu, f"Com_Error {mu.reg_read(UX.UC_X86_REG_RCX) & 0xFFFFFFFF:#x} {fmt!r} {shown}")


def vertex_setup(args, cache, null_images=(), counts=None):
    """args: [(type, dest, (index, firstRow, rowCount) or code image index)]; cache: {dest: "current"|"stale"|value}."""
    versions = [rng.randrange(1, 0x10000) for _ in range(0x54)]
    matrix_versions = [rng.randrange(1, 0x10000) for _ in range(16)]
    consts = floats(0x54 * 4)
    rows = floats(64 * 4 * 4)
    image_states = bytes(rng.randrange(256) for _ in range(30))
    decode = struct.pack("<32I", *(rng.randrange(1 << 26) for _ in range(32)))
    cache = {d: v for d, v in cache.items() if any(a[1] == d and isinstance(a[2], tuple) for a in args)}

    def run(w):
        D.make_device(w)
        w.write(DECODE_TABLE, decode)
        w.write(MATRIX_ROWS, rows)
        source = bytearray(0x1780)
        source[0xE00:0xE00 + len(consts)] = consts
        for i in range(30):
            if i not in null_images:
                struct.pack_into("<Q", source, 0x1340 + 8 * i, CODE_IMAGES + 0x10 * i)
        source[0x1430:0x1430 + 30] = image_states
        struct.pack_into("<84H", source, 0x163C, *versions)
        struct.pack_into("<16H", source, 0x1754, *matrix_versions)
        w.write(SOURCE, bytes(source))
        for i in range(30):
            w.write(CODE_IMAGES + 0x10 * i, struct.pack("<Q", 0x1A6E0000 + i) + bytes([0, 0, 0, i & 1]) + bytes(4))
        names = w.alloc(b"".join(f"code{i:02}".encode() + b"\0" for i in range(30)))
        w.write(0x144432508, struct.pack("<30Q", *(names + 7 * i for i in range(30))))
        arg_bytes = b""
        for t, dest, payload in args:
            u = struct.pack("<HBB", *payload) if isinstance(payload, tuple) else struct.pack("<I", payload)
            arg_bytes += struct.pack("<HH4x", t, dest) + u + bytes(4)
        w.write(ARGS, arg_bytes + bytes(16))
        state = bytearray(0xBE0)
        struct.pack_into("<Q", state, 0x110, D.DEVICE)
        struct.pack_into("<Q", state, 0x178, w.alloc(bytes(0x18) + bytes(counts or (len(args), 0, 0)) + bytes(5)
                                                    + struct.pack("<Q", ARGS)))
        for dest, value in cache.items():
            t, d, payload = next(a for a in args if a[1] == dest and isinstance(a[2], tuple))
            index, first, count = payload
            routing = index | first << 16 | count << 24
            version = versions[index] if index < 0x54 else matrix_versions[(index - 0x54) >> 2]
            if value == "current":
                value = version << 32 | routing
            elif value == "stale":
                value = (version ^ 1) << 32 | routing
            struct.pack_into("<Q", state, 0x190 + 8 * dest, value)
        w.write(STATE, bytes(state))
        w.write(CONTEXT, struct.pack("<QQ", SOURCE, STATE))
    return run


def code_arg(dest=None):
    if rng.random() < 0.5:
        index, first, count = rng.randrange(0x54), rng.randrange(4), rng.randrange(1, 5)
    else:
        index, first, count = rng.randrange(0x54, 0x54 + 64), rng.randrange(4), rng.randrange(1, 5)
    return (4, rng.randrange(60) if dest is None else dest, (index, first, count))


def vertex_specs(with_skipped, with_samplers):
    out = []
    for _ in range(70):
        args = [(rng.randrange(4), rng.randrange(60), (0, 0, 1)) for _ in range(rng.randrange(3) if with_skipped else 0)]
        dests = rng.sample(range(56), rng.randrange(1, 6))
        args += [code_arg(d) for d in dests]
        if with_samplers:
            args += [(5, rng.randrange(16), rng.randrange(30)) for _ in range(rng.randrange(4))]
        if rng.random() < 0.3:
            args.append((6, 1, (0, 0, 1)))
        cache = {d: rng.choice(("current", "stale", 0)) for d in dests}
        out.append((args, cache))
    return out


VERTEX_FAKES = {"R_GetCodeMatrix": fake_code_matrix, "Com_Error": fake_com_error}

CASES += [
    {"name": "R_SetVertexShaderConstantFromCode", "ret": "void", "builds": ["iw5mp_ship"], "fakes": VERTEX_FAKES,
     "inputs": [{"args": [CONTEXT, ARGS], "setup": vertex_setup(a[:1], c)}
                for a, c in vertex_specs(False, False) if a[0][0] == 4]},
    {"name": "R_SetPassVertexShaderStableArguments", "ret": "void", "builds": ["iw5mp_ship"], "fakes": VERTEX_FAKES,
     "inputs": [{"args": [CONTEXT, n, ARGS], "setup": vertex_setup(a, c)}
                for a, c in vertex_specs(True, False) for n in sorted({1, len(a)})]},
    {"name": "R_SetupPassPerPrimArgs", "ret": "void", "builds": ["iw5mp_ship"], "fakes": VERTEX_FAKES,
     "inputs": [{"args": [CONTEXT], "setup": vertex_setup(a, c)} for a, c in vertex_specs(False, False)]},
    {"name": "R_SetPassShaderObjectArguments", "ret": "void", "builds": ["iw5mp_ship"], "fakes": VERTEX_FAKES,
     "inputs": [{"args": [CONTEXT, n, ARGS], "setup": vertex_setup(a, c, nulls)}
                for a, c in vertex_specs(False, True) for n in sorted({1, len(a)})
                for nulls in ((), tuple(range(0, 30, 3)))]},
    {"name": "R_GetTextureFromCode", "ret": "uint64", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [SOURCE, i, D.OBJECTS + 0x1E8000], "setup": vertex_setup([], {})} for i in range(30)]},
    {"name": "R_TextureFromCodeError", "ret": "void", "builds": ["iw5mp_ship"], "fakes": VERTEX_FAKES,
     "inputs": [{"args": [SOURCE, i], "setup": vertex_setup([], {})} for i in range(30)]},
]


# R_SetSamplerFromMaterial (1401FC480): texture definitions in scratch, the water and the context's state in OBJECTS
# (so the water's time and the sampler caches are compared). R_UploadWaterTexture and R_OverrideGrayscaleImage are
# logging fakes (the latter returns a distinct image per setting).
WATER = D.OBJECTS + 0x1E4000
OVERRIDE_IMAGES = D.OBJECTS + 0x1E6000
DVARS_AT = {"r_drawWater": 0x14442EDD0, "r_colorMap": 0x14442EC28, "r_detailMap": 0x14442EC30,
            "r_normalMap": 0x14442EC38, "r_specularMap": 0x14442EC40}


def fake_upload_water(mu):
    water = struct.unpack("<Q", bytes(mu.mem_read(mu.reg_read(UX.UC_X86_REG_RCX), 8)))[0]
    xmm1 = mu.reg_read(UX.UC_X86_REG_XMM1) & 0xFFFFFFFF
    D.log_line(mu, f"R_UploadWaterTexture {water:#x} {xmm1:#x}")


def fake_override_gray(mu):
    setting, dvar = mu.reg_read(UX.UC_X86_REG_RCX) & 0xFFFFFFFF, mu.reg_read(UX.UC_X86_REG_RDX)
    D.log_line(mu, f"R_OverrideGrayscaleImage {setting:#x} {dvar:#x}")
    return OVERRIDE_IMAGES + 0x10 * (setting & 7)


def material_sampler_setup(defs, settings, water_time, scene_time, world_time):
    """defs: [(nameHash, samplerState, semantic, mapType)]; settings: dvar name -> value."""
    decode = struct.pack("<32I", *(rng.randrange(1 << 26) for _ in range(32)))

    def run(w):
        D.make_device(w)
        w.write(DECODE_TABLE, decode)
        for name, va in DVARS_AT.items():
            value = settings.get(name, 1)
            w.write(va, struct.pack("<Q", w.alloc(bytes(0x10) + struct.pack("<i", value) + bytes(0x40))))
        w.write(0x144432504, struct.pack("<i", settings.get("rg.colorMap", 1)))
        w.write(0x14443249C, bytes([settings.get("overrides", 0)]))
        w.write(0x144432618, struct.pack("<f", world_time))
        w.write(0x144431AA8, struct.pack("<Q", D.OBJECTS + 0x1E7000))
        w.write(0x144431AB0, struct.pack("<Q", D.OBJECTS + 0x1E7100))
        for va in (D.OBJECTS + 0x1E7000, D.OBJECTS + 0x1E7100):
            w.write(va, struct.pack("<Q", va ^ 0x9000000) + bytes(8))
        for i in range(8):
            w.write(OVERRIDE_IMAGES + 0x10 * i, struct.pack("<Q", 0x0E0E0000 + i) + bytes([3, 0, 0, i & 1]) + bytes(4))
        table = b""
        for i, (hash_, sampler, semantic, map_type) in enumerate(defs):
            image = D.OBJECTS + 0x1E5000 + 0x20 * i
            w.write(image, struct.pack("<Q", 0x1E000000 + i) + bytes([map_type, 0, 0, i & 1]) + bytes(4))
            target = WATER + 0x80 * i if semantic == 11 else image
            if semantic == 11:
                w.write(target, struct.pack("<f", water_time) + bytes(0x54) + struct.pack("<Q", image))
            table += struct.pack("<IBBBBQ", hash_, 0, 0, sampler, semantic, target)
        w.write(ARGS + 0x100, table)
        source = bytearray(0x1830)
        struct.pack_into("<f", source, 0x17CC, scene_time)
        source[0x181E] = settings.get("useOverrides", 0)
        w.write(SOURCE, bytes(source))
        state = bytearray(0xBE0)
        struct.pack_into("<Q", state, 0x110, D.DEVICE)
        w.write(STATE, bytes(state))
        w.write(CONTEXT, struct.pack("<QQ", SOURCE, STATE))
    return run


def material_sampler_inputs():
    out = []
    for _ in range(160):
        n = rng.randrange(1, 6)
        defs = [(0x100 + i, rng.randrange(256), rng.choice((0, 2, 3, 5, 8, 11, 12, 13)), rng.choice((2, 3, 3)))
                for i in range(n)]
        settings = {"overrides": rng.randrange(2), "useOverrides": rng.randrange(2), "rg.colorMap": rng.randrange(3),
                    "r_drawWater": rng.randrange(2), "r_detailMap": rng.randrange(2), "r_normalMap": rng.randrange(2),
                    "r_specularMap": rng.randrange(3)}
        water_time, scene_time, world_time = rng.choice(((1.0, 1.0, 2.0), (1.0, 2.0, 1.0), (3.0, 4.0, 5.0)))
        pick = rng.randrange(n)
        sampler_type = rng.randrange(2)  # vertex samplers 0-3, pixel samplers 0-15
        arg = struct.pack("<HH4xI4x", 2, rng.randrange(16 if sampler_type else 4), 0x100 + pick)
        setup = material_sampler_setup(defs, settings, water_time, scene_time, world_time)
        out.append({"args": [sampler_type, CONTEXT, arg, ARGS + 0x100 + 0x10 * rng.randrange(pick + 1)],
                    "setup": setup})
    return out


CASES += [{"name": "R_SetSamplerFromMaterial", "ret": "uint64", "builds": ["iw5mp_ship"],
           "fakes": {"R_UploadWaterTexture": fake_upload_water, "R_OverrideGrayscaleImage": fake_override_gray},
           "inputs": material_sampler_inputs()}]


# R_SetPassShaderStableArguments (1401FC080), R_UpdateVertexDecl (1401FCBC0) and R_SetupPass (1401FC840): one world
# of a material (constants, textures, state bits), a technique of passes, and the context, with every callee real
# except the logging fakes above.
PASS_FAKES = dict(VERTEX_FAKES, R_UploadWaterTexture=fake_upload_water, R_OverrideGrayscaleImage=fake_override_gray)
TEXTURE_HASHES = [0x700 + i for i in range(5)]


def random_stable_args():
    args = []
    for h in sorted(rng.sample(HASHES, rng.randrange(3))):  # in table order, as materials are built
        args.append((0, rng.randrange(60), h))
    args += [(1, rng.randrange(60), None) for _ in range(rng.randrange(3))]
    for t, limit in ((2, 4), (3, 16)):
        picks = sorted(rng.sample(range(len(TEXTURE_HASHES)), rng.randrange(0, 3)))
        args += [(t, rng.randrange(limit), TEXTURE_HASHES[i]) for i in picks]
    args += [code_arg() for _ in range(rng.randrange(3))]
    args += [(5, rng.randrange(16), rng.randrange(30)) for _ in range(rng.randrange(3))]
    if rng.random() < 0.3:
        args.append((6, 2, (0, 0, 1)))
    return args or [(1, 0, None)]


def pass_world(passes, tech_type, entry, cached_bits, decl_type, cached_shaders, state_at=STATE, source_at=SOURCE,
               extra=None):
    """passes: [(args, decl types present, has pixel shader)]."""
    versions = [rng.randrange(1, 0x10000) for _ in range(0x54)]
    matrix_versions = [rng.randrange(1, 0x10000) for _ in range(16)]
    consts = floats(0x54 * 4)
    rows = floats(64 * 4 * 4)
    decode = struct.pack("<32I", *(rng.randrange(1 << 26) for _ in range(32)))
    constant_table = b"".join(struct.pack("<I", h) + bytes(12) + floats(4) for h in HASHES)
    bits = [struct.pack("<II", rng.randrange(1 << 32), rng.randrange(1 << 32)) for _ in range(12)]
    literals = [floats(4) for _ in range(64)]
    samplers = [(rng.randrange(256), rng.choice((0, 2, 5, 8))) for _ in TEXTURE_HASHES]

    def run(w):
        D.make_device(w)
        w.write(DECODE_TABLE, decode)
        w.write(MATRIX_ROWS, rows)
        for name, va in DVARS_AT.items():
            w.write(va, struct.pack("<Q", w.alloc(bytes(0x10) + struct.pack("<i", 1) + bytes(0x40))))
        w.write(0x14443249C, b"\0")
        for va in (0x14442EBC8, 0x14442EBD0, 0x14442EBD8):  # the polygon offset dvars R_ChangeState_1 reads
            w.write(va, struct.pack("<Q", w.alloc(bytes(0x10) + struct.pack("<f", -1.5) + bytes(0x40))))
        source = bytearray(0x1830)
        source[0xE00:0xE00 + len(consts)] = consts
        for i in range(30):
            struct.pack_into("<Q", source, 0x1340 + 8 * i, CODE_IMAGES + 0x10 * i)
        struct.pack_into("<84H", source, 0x163C, *versions)
        struct.pack_into("<16H", source, 0x1754, *matrix_versions)
        w.write(source_at, bytes(source))
        for i in range(30):
            w.write(CODE_IMAGES + 0x10 * i, struct.pack("<Q", 0x1A6E0000 + i) + bytes([0, 0, 0, i & 1]) + bytes(4))
        textures = b""
        for i, (h, (sampler, semantic)) in enumerate(zip(TEXTURE_HASHES, samplers)):
            image = D.OBJECTS + 0x1E5000 + 0x20 * i
            w.write(image, struct.pack("<Q", 0x1E000000 + i) + bytes([3, 0, 0, i & 1]) + bytes(4))
            textures += struct.pack("<IBBBBQ", h, 0, 0, sampler, semantic, image)
        material_name = w.alloc(b"mc/test_material\0")
        entries = bytearray(0x48)
        entries[tech_type] = entry
        material = w.alloc(struct.pack("<Q", material_name) + bytes(0x18) + bytes(entries)
                           + struct.pack("<QQQ", w.alloc(textures), w.alloc(constant_table), w.alloc(b"".join(bits))))
        body = b""
        arg_at = ARGS
        for p, (args, decl_types, has_ps) in enumerate(passes):
            decl = bytearray(0xB0)
            for t in decl_types:
                struct.pack_into("<Q", decl, 0x30 + 8 * t, 0xDEC10000 + 0x100 * p + t)
            vs = w.alloc(struct.pack("<QQ", w.alloc(f"vs_{p}\0".encode()), 0x5A000000 + p))
            ps = w.alloc(struct.pack("<QQ", 0, 0x7B000000 + p)) if has_ps else 0
            arg_bytes = b""
            for k, (t, dest, payload) in enumerate(args):
                if t == 1:
                    u = struct.pack("<Q", w.alloc(literals[k]))
                elif isinstance(payload, tuple):
                    u = struct.pack("<HBB", *payload) + bytes(4)
                else:
                    u = struct.pack("<Q", payload)
                arg_bytes += struct.pack("<HH4x", t, dest) + u
            w.write(arg_at, arg_bytes + bytes(16))
            body += struct.pack("<QQQ", w.alloc(bytes(decl)), vs, ps) + bytes([0, 0, len(args)]) + bytes(5) \
                + struct.pack("<Q", arg_at)
            arg_at += len(arg_bytes) + 16
        technique = w.alloc(struct.pack("<QHH4x", w.alloc(b"tech\0"), 0, len(passes)) + body)
        state = bytearray(0xBE0)
        struct.pack_into("<Q", state, 0x110, D.DEVICE)
        struct.pack_into("<i", state, 0x120, decl_type)
        struct.pack_into("<Q", state, 0x158, cached_shaders[0])
        struct.pack_into("<Qi4xQ", state, 0x160, material, tech_type, technique)
        struct.pack_into("<Q", state, 0x178, technique + 0x10)
        struct.pack_into("<II", state, 0xB94, *cached_bits)
        struct.pack_into("<QQ", state, 0xBA8, cached_shaders[1], cached_shaders[2])
        w.write(state_at, bytes(state))
        w.write(CONTEXT, struct.pack("<QQ", source_at, state_at))
        if extra:
            extra(w)
    return run


def pass_inputs(kind):
    out = []
    for _ in range(80):
        passes = [(random_stable_args(), sorted(rng.sample((0, 1, 2, 15), rng.randrange(0, 5))), rng.random() < 0.8)
                  for _ in range(rng.randrange(1, 4))]
        tech_type, entry = rng.randrange(0x48), rng.randrange(8)
        cached_bits = (rng.randrange(1 << 32), rng.randrange(1 << 32))
        decl_type = rng.choice((0, 1, 2, 15))
        cached = (rng.choice((0, 0xDEC10000 + decl_type)), rng.choice((0, 1)), rng.choice((0, 1)))
        setup = pass_world(passes, tech_type, entry, cached_bits, decl_type, cached)
        if kind == "stable":
            args = passes[0][0]
            for n in sorted({1, len(args)}):
                out.append({"args": [CONTEXT, n, ARGS], "setup": setup})
        elif kind == "decl":
            out.append({"args": [STATE], "setup": setup})
        else:
            out.append({"args": [CONTEXT, rng.randrange(len(passes))], "setup": setup})
    return out


CASES += [
    {"name": "R_SetPassShaderStableArguments", "ret": "void", "builds": ["iw5mp_ship"], "fakes": PASS_FAKES,
     "inputs": pass_inputs("stable")},
    {"name": "R_UpdateVertexDecl", "ret": "void", "builds": ["iw5mp_ship"], "fakes": PASS_FAKES,
     "inputs": pass_inputs("decl")},
    {"name": "R_SetupPass", "ret": "void", "builds": ["iw5mp_ship"], "fakes": PASS_FAKES, "inputs": pass_inputs("pass")},
]



# R_SetupPassPerObjectArgs (1401FC9B0) and RB_EndTessSurface (1401B81F0). RB_EndTessSurface works on the global
# gfxCmdBufState / gfxCmdBufSourceState, so the same world is put there, with tess data and dynamic buffers.
G_STATE, G_SOURCE = 0x144191090, 0x144191C70
TESS_INDEXES, TESS_VERTS, TESS_COUNTS = 0x143F8F0C0, 0x143F64780, 0x14418F0C8
DYN_RECORDS = D.OBJECTS + 0x1EC000


def tess_extra(index_count, vertex_count, vb_used, ib_used, dirty):
    indices = struct.pack(f"<{index_count}H", *(rng.randrange(vertex_count or 1) for _ in range(index_count)))
    verts = bytes(rng.randrange(256) for _ in range(vertex_count * 0x20))

    def run(w):
        buffers = D.make_buffers(w, 3)
        w.write(DYN_RECORDS, struct.pack("<iiQ", ib_used, 0x2000, buffers[0]) + struct.pack("<iiQ", 0, 0x2000, buffers[1])
                + struct.pack("<iiQ", vb_used, 0x8000, buffers[2]))
        w.write(0x14419D138, struct.pack("<iiQ", 0, 0x2000, buffers[1]))
        w.write(0x14419D150, struct.pack("<Q", DYN_RECORDS))
        w.write(0x14419D1A8, struct.pack("<Q", DYN_RECORDS + 0x20))
        w.write(TESS_INDEXES, indices)
        w.write(TESS_VERTS, verts)
        w.write(TESS_COUNTS, struct.pack("<Ii", index_count, vertex_count))
        w.write(0x14418F160, struct.pack("<f", 0.75))
        w.write(G_SOURCE + 0x17F8, struct.pack("<4i", 10, 20, 300, 200))
        w.write(G_SOURCE + 0x180C, struct.pack("<iii", 0, 640, 480))
        w.write(G_SOURCE + 0x181C, bytes([dirty]))
    return run


def tess_inputs():
    out = []
    for _ in range(40):
        passes = [(random_stable_args(), [0], rng.random() < 0.8) for _ in range(rng.randrange(1, 3))]
        tris = rng.randrange(1, 20)
        extra = tess_extra(tris * 3, rng.randrange(3, 40), rng.choice((0, 0x100, 0x7F00)), rng.choice((0, 0x30, 0x1FF0)),
                           rng.randrange(2))
        setup = pass_world(passes, rng.randrange(0x48), rng.randrange(8), (0, 0), 0, (0, 0, 0), G_STATE, G_SOURCE, extra)
        out.append({"args": [], "setup": setup})
    return out


CASES += [
    {"name": "R_SetupPassPerObjectArgs", "ret": "void", "builds": ["iw5mp_ship"], "fakes": PASS_FAKES,
     "inputs": [{"args": [CONTEXT], "setup": vertex_setup(a, c, (), (0, len(a), 0))} for a, c in vertex_specs(False, True)]
     + [{"args": [CONTEXT], "setup": vertex_setup(a, c, (), (1, len(a) - 1, 0))} for a, c in vertex_specs(False, True)
        if len(a) > 1]},
    {"name": "RB_EndTessSurface", "ret": "void", "builds": ["iw5mp_ship"], "fakes": PASS_FAKES, "inputs": tess_inputs()},
]
