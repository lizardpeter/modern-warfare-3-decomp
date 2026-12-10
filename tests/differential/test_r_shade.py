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
