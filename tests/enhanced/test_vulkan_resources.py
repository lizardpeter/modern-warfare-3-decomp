"""The Vulkan renderer's textures and buffers as the engine sees them (enhanced/gfx_vk/engine/r_image.cpp, r_buffers.cpp)
against the original functions.

Each original runs on the fake Direct3D device with the inputs of its differential test (tests/differential/test_r_image.py,
test_r_buffers.py, test_r_state.py, test_r_create.py, test_r_model_lighting.py), and its Vulkan version on the same inputs.
What the replacement asks of the engine's Vulkan layer (engine.h: VkTexture_Create, VkGeometryBuffer_Lock...) is caught here
and written to the same log as the Direct3D call that means the same, from Direct3D's documentation, so the two logs, every
engine global and structure, and the texels and vertices written must be equal. That the layer then does what Direct3D
would is tests/vulkan/engine/test_resources.cpp's part.
"""
import struct

from unicorn import x86_const as X

import fake_d3d9 as D
import test_r_buffers as B
import test_r_create as C
import test_r_image as I
import test_r_model_lighting as L
import test_r_state as S

BUILDS = ["iw5mp_ship"]
OUT_OF_MEMORY = 0x8876017C  # what a creation that fails reports, whatever Vulkan's reason
SEEN = {}


def u32(v):
    return v & 0xFFFFFFFF


def next_object(mu, kind):
    """What the fake device hands out next, by its own counters (fake_d3d9.make_objects and make_buffers)."""
    SEEN["made"] = SEEN.get("made", 0) + 1
    if SEEN.get("fail"):
        return 0
    at = SEEN.get(kind, 0)
    SEEN[kind] = at + 1
    return (D.OBJECTS_AT if kind == "objects" else D.BUFFERS) + 0x40 * at


def texture_create(mu):
    p = struct.unpack("<8I3?", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RCX), 35)))
    width, height, depth, levels, usage, pool, fmt, samples, cube, volume, srgb = p
    SEEN.setdefault("srgb", []).append(srgb)
    if SEEN.get("depth surface") and usage == 2:
        assert (depth, levels, pool, cube, volume, srgb) == (1, 1, 0, 0, 0, 0)
        D.log_line(mu, f"dev.CreateDepthStencilSurface {width:#x} {height:#x} {fmt:#x} {samples:#x} 0x0 0x0 &out 0x0")
        return next_object(mu, "objects")
    assert samples == 0 and (volume or depth == 1) and not (cube and (volume or width != height or usage))
    size = f"{width:#x}" if cube else f"{width:#x} {height:#x}" + (f" {depth:#x}" if volume else "")
    name = "CreateCubeTexture" if cube else "CreateVolumeTexture" if volume else "CreateTexture"
    D.log_line(mu, f"dev.{name} {size} {levels:#x} {usage:#x} {fmt:#x} {pool:#x} &out 0x0")
    return next_object(mu, "objects")


def buffer_create(mu):
    size, index, dynamic = (u32(mu.reg_read(r)) for r in (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8))
    name, fmt = ("CreateIndexBuffer", 0x65) if index & 0xFF else ("CreateVertexBuffer", 0)
    # D3DUSAGE_WRITEONLY, and _DYNAMIC; D3DPOOL_DEFAULT
    D.log_line(mu, f"dev.{name} {size:#x} {0x208 if dynamic & 0xFF else 8:#x} {fmt:#x} 0x0 &out null")
    return next_object(mu, "buffers")


def buffer_lock(mu):
    buffer, offset, size, flags = (mu.reg_read(r) for r in (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8,
                                                          X.UC_X86_REG_R9))
    D.log_line(mu, f"{buffer:#x}.Lock {u32(offset):#x} {u32(size):#x} &out {u32(flags):#x}")
    if SEEN.get("lock fails"):
        return 0
    memory, each = SEEN.get("memory", (D.BUFFER_MEMORY, D.BUFFER_SIZE))
    return memory + each * ((buffer - D.BUFFERS) // 0x40) + u32(offset)


def on_buffer(name):
    return lambda mu: D.log_line(mu, f"{mu.reg_read(X.UC_X86_REG_RCX):#x}.{name} ")


LAYER = {"VkTexture_Create": texture_create, "VkGeometryBuffer_Create": buffer_create, "VkGeometryBuffer_Lock": buffer_lock,
         "VkGeometryBuffer_Unlock": on_buffer("Unlock"), "VkGeometryBuffer_Release": on_buffer("Release"),
         "VkTexture_AddReference": on_buffer("AddRef")}


def unlogged(writes):
    """(the log's lines, everything else written)."""
    log = bytearray(D.LOG_SIZE)
    rest = {}
    for a, b in writes.items():
        if D.LOG <= a < D.LOG + D.LOG_SIZE:
            log[a - D.LOG] = b[0]
        else:
            rest[a] = b
    return D.calls(bytes(log)), rest


def compare(ctx, name, case, fakes=None, layer=None, replacement=None, ret=None, seen=None, lines=lambda x: x, imports=None,
            observe=None, value=True):
    """One input through both. Returns what the original did: "fault" when it crashes on it (then nothing is compared)."""
    args, setup = case["args"], case.get("setup")
    ctx.imports(imports or {})
    hooks, watch = ctx.hooks(fakes or {}), ctx.hooks(observe or {})
    want = ctx.m.call(ctx.original(name) if isinstance(name, str) else name, args, ret or "void", setup, hooks, watch)
    if isinstance(want[0], str):
        return "fault"
    SEEN.clear()
    SEEN.update(seen or {})
    vk = ctx.enhanced(replacement or f"Vk_{name}")
    got = ctx.m.call(vk, args, ret or "void", setup, {**hooks, **ctx.hooks({**LAYER, **(layer or {})})}, watch)
    where = f"{name} {[hex(a) if isinstance(a, int) else a for a in args]}"
    assert not (isinstance(got[0], str) and got[0].startswith("fault")), f"{where}: {got[0]}"
    assert not value or want[0] == got[0], f"{where}: returned {got[0]:#x}, the original {want[0]:#x}"
    want_log, want_writes = unlogged(ctx.canon.writes(want[2]))
    got_log, got_writes = unlogged(ctx.canon.writes(got[2]))
    want_log, got_log = lines(want_log), lines(got_log)
    for i in range(max(len(want_log), len(got_log))):
        a, b = (x[i] if i < len(x) else "(nothing)" for x in (want_log, got_log))
        assert a == b, f"{where}: call {i} is\n  {b}\nfor the original's\n  {a}"
    diff = sorted(a for a in set(want_writes) | set(got_writes) if want_writes.get(a) != got_writes.get(a))
    assert not diff, f"{where}: " + ", ".join(f"{a:#x} is {got_writes.get(a)}, the original's {want_writes.get(a)}" for a in diff[:6])
    return "ok"


def cases(module, name):
    return next(c for c in module.CASES if c["name"] == name)


def one_error(log):
    """The creation tests fail with Direct3D's INVALIDCALL; Vulkan has one code for every reason."""
    return [l.replace("0x8876086c", "0x8876017c").replace("0x8007000e", "0x8876017c") for l in log]


def fails(case, *results):
    """Whether the input's fake device fails its creations: the result is in the setup's closure."""
    values = [c.cell_contents for c in case["setup"].__closure__ or () if isinstance(c.cell_contents, int)]
    nested = [c.cell_contents for c in case["setup"].__closure__ or () if callable(c.cell_contents)]
    return any(v in results for v in values) or any(fails({"setup": n}, *results) for n in nested if n.__closure__)


def lock_message(log):
    """The message of a failed lock has one argument; the test's fake logs whatever is in the next one's register too."""
    return [l.rsplit(" ", 1)[0] if "didn't lock" in l else l for l in one_error(log)]


HR = (0x8876086C, 0x8007000E)


def check_creating_textures(ctx):
    done = 0
    for name in ("Image_Create1DTexture_PC", "Image_Create2DTexture_PC", "Image_Create3DTexture_PC", "Image_CreateCubeTexture_PC",
                 "R_InitFullscreenRenderTargetImage"):
        for case in cases(I, name)["inputs"]:
            fail = fails(case, *HR)
            seen = {"fail": fail, "depth surface": name == "R_InitFullscreenRenderTargetImage"}
            assert compare(ctx, name, case, I.FAKES, seen=seen, lines=one_error) == "ok"
            done += 1
            if name.startswith("Image"):
                assert SEEN["srgb"] == [True], f"{name}: {SEEN['srgb']}"  # the test's image: flags 0xB
    # the image's own flag makes sRGB reads
    for name, args in (("Image_Create1DTexture_PC", [8, 1, 0, 0x32]), ("Image_Create2DTexture_PC", [8, 8, 1, 0, 0x15]),
                       ("Image_Create3DTexture_PC", [8, 8, 8, 1, 0, 0x15]), ("Image_CreateCubeTexture_PC", [8, 1, 0x15])):
        for flags in (0, 1, 2, 5):
            def setup(w, flags=flags):
                I.world()(w)
                w.write(I.IMAGE + 0xB, bytes([flags]))
            assert compare(ctx, name, {"args": [I.IMAGE, *args], "setup": setup}, I.FAKES) == "ok"
            assert SEEN["srgb"] == [bool(flags & 1)], f"{name}: image flags {flags}: {SEEN['srgb']}"
            done += 1
    assert done == 607, done


def check_load_texture(ctx):
    done = 0
    for case in cases(I, "Load_Texture")["inputs"]:
        assert compare(ctx, "Load_Texture", case, I.LOAD_FAKES) == "ok"
        done += 1
    assert done > 150, done


def check_uploads(ctx):
    """The original locks a level and copies; the replacement writes a box. Both leave the same bytes at the test's pitches."""
    done = 0
    for name in ("Image_UploadData", "Image_Upload3D_CopyData_PC"):
        # every format in every kind of texture, with two of the twelve sizes, levels and paddings of each; of the volumes'
        # own function, the levels with more than one slice
        uploads = [(t, s, f, mip, pad, 1) for i, (t, s, f, mip, pad) in enumerate(I.UPLOADS)
                   if ((i % 12 - i // 12) % 6 == 0 if name == "Image_UploadData" else t == 4 and mip < 2 and pad)]
        uploads += [(t, (8, 8, 1), 0x15, mip, 0, 0) for t in (3, 5) for mip in (0, 1, 32, 33) if name == "Image_UploadData"]
        for map_type, size, fmt, mip, pad, cubes in uploads:
            wrote = []

            def write(mu):
                stack = mu.reg_read(X.UC_X86_REG_RSP)
                texture, face, level, x = (mu.reg_read(r) for r in (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9))
                rest = struct.unpack("<8Q", bytes(mu.mem_read(stack + 0x28, 64)))
                y, z, width, height, depth, texels, row_pitch, slice_pitch = (*(u32(v) for v in rest[:5]), rest[5], *(u32(v) for v in rest[6:]))
                assert texture == D.OBJECTS_AT and not (u32(x) or y or z)
                shift = mip & 31
                assert (width, height) == tuple(max(v >> shift, 1) for v in size[:2])
                assert depth == (max(size[2] >> shift, 1) if map_type == 4 else 1)
                where = [u32(level)] if map_type in (3, 4) else [u32(face), u32(level)]
                if len(where) == 1:
                    assert u32(face) == 0
                D.log_line(mu, "lock " + " ".join(f"{v:#x}" for v in where) + " 0xdead 0x0 0x0")
                D.log_line(mu, "unlock " + " ".join(f"{v:#x}" for v in where))
                block = 4 if fmt in I.BLOCKS else 1
                row, rows = I.stride(fmt, width), (height + block - 1) // block
                pitch = row + pad
                for s in range(depth):
                    for r in range(rows):
                        data = bytes(mu.mem_read(texels + s * slice_pitch + r * row_pitch, row))
                        mu_write(mu, I.PIXELS + s * (I.stride(fmt, width) + pad) * height + s * 2 * pad + r * pitch, data)
                wrote.append(level)
                return 1

            def mu_write(mu, at, data):
                ctx.m.program_write(at, data)
            # a format whose texels the original's copy leaves out: it locks and unlocks, and nothing changes
            unknown = fmt not in (0x15, 0x16, 0x72, 0x1C, 0x32, 0x33, 0x74, *I.BLOCKS)
            args = [I.IMAGE, fmt, mip, I.SRC] if name.endswith("3D_CopyData_PC") else [I.IMAGE, fmt, 4 if map_type == 5 else 0, mip, I.SRC]
            case = {"args": args, "setup": I.upload_world(map_type, size, fmt, mip & 31, pad, cubes)}
            result = compare(ctx, name, case, layer={"VkTexture_Write": write}, lines=(lambda log: []) if unknown else lambda log: log)
            assert result == "ok"
            assert not (unknown and wrote), f"{name}: format {fmt:#x} written"
            done += 1
    assert done == 15 * 4 * 2 + 8 + 15 * 4, done


def check_surface(ctx):
    """A texture stands for its own surface: one reference more, the same pointer."""
    logged = []

    def setup(w):
        D.make_device(w)
        w.write(D.OBJECTS + 0x1000, struct.pack("<Q", 0x12345678))
    got = ctx.m.call(ctx.enhanced("Vk_Image_GetSurface"), [D.OBJECTS + 0x1000], "uint64", setup,
                     ctx.hooks({"VkTexture_AddReference": lambda mu: logged.append(mu.reg_read(X.UC_X86_REG_RCX))}))
    assert got[0] == 0x12345678 and logged == [0x12345678], f"{got[0]} {logged}"


def check_making_buffers(ctx):
    done = 0
    for name in ("R_AllocDynamicVertexBuffer", "sub_1401C1FE0", "R_AllocStaticVertexBuffer"):
        for load in (0, 1):
            for create in (0, 0x8007000E):
                for lock in (0, 0x8876086C):
                    for size in (0x10, 0x4000):
                        case = {"args": [B.OUT, size], "setup": B.world(load, create, lock)}
                        # the message box of a failure ends the game; the original goes on with a buffer that isn't there
                        if name == "R_AllocStaticVertexBuffer" and create and load:
                            continue
                        broken = name == "R_AllocStaticVertexBuffer" and lock and load
                        seen = {"fail": create, "lock fails": lock}
                        assert compare(ctx, name, case, B.FAKES, seen=seen, ret="uint64", value=not broken,
                                       lines=lock_message) == "ok"
                        done += 1
    for name in ("R_InitDynamicVertexBufferState", "R_CreateDynamicBuffers"):
        for case in cases(B, name)["inputs"]:
            fakes = dict(B.FAKES, R_InitTempSkinBuf=B.fake_temp_skin)
            assert compare(ctx, name, case, fakes, seen={"fail": fails(case, *HR)}, lines=one_error) == "ok"
            done += 1
    # Load_VertexBuffer (1401C1EE0): with and without data, and on a server
    for load in (0, 1):
        for data in (0, 1):
            def setup(w, load=load):
                B.world(load, 0, 0)(w)
                w.write(D.OBJECTS + 0x2000, bytes(i * 7 & 0xFF for i in range(0x300)))
            case = {"args": [B.OUT, D.OBJECTS + 0x2000 if data else 0, 0x2C4], "setup": setup}
            # the exe's R_AllocStaticVertexBuffer, called by both, makes and locks the fake device's buffer
            assert compare(ctx, 0x1401C1EE0, case, B.FAKES, replacement="Vk_sub_1401C1EE0") == "ok"
            done += 1
    for case in cases(C, "R_CreateParticleCloudBuffer")["inputs"]:
        spec = cases(C, "R_CreateParticleCloudBuffer")
        assert compare(ctx, "R_CreateParticleCloudBuffer", case, imports=spec["imports"]) == "ok"
        done += 1
    assert done > 45, done


def check_locking_buffers(ctx):
    done = 0
    fakes = {"Sys_DirectXFatalError": S.fake_fatal}
    for case in cases(S, "R_LockIndexBuffer")["inputs"]:
        fail = fails(case, *HR)
        assert compare(ctx, "R_LockIndexBuffer", case, fakes, seen={"lock fails": fail}, ret="uint64", value=not fail) == "ok"
        done += 1
    for case in cases(S, "R_UnlockIndexBuffer")["inputs"]:
        assert compare(ctx, "R_UnlockIndexBuffer", case) == "ok"
        done += 1
    # the draw takes the index buffer from the state, which is compared: SetIndices has nothing left to do
    set_indices = lambda log: [l for l in log if not l.startswith("dev.SetIndices")]
    for case in cases(S, "R_SetIndexData")["inputs"]:
        assert compare(ctx, "R_SetIndexData", case, ret="int", lines=set_indices) == "ok"
        done += 1
    assert done > 30, done


def check_model_lighting(ctx):
    """The original's lock of the whole volume (and with r_altModelLightingUpdate, its dirty boxes and UpdateTexture)."""
    done = 0
    for alt in (0, 1):
        for row_pitch, slice_pitch in ((0x400, 0x4000), (0x440, 0x5000), (0x400, 0x3000)):
            rows = 4 if slice_pitch >= 0x4000 else 3
            for patches in ([], [(0, 0, 0xFF804020)], [(63, 0, 5)], [(64, 3, 5)], [(64 * rows - 1, 0, 0x12345678)],
                            [(i * 13 % (64 * rows), i % 3, 0x01010101 * i | 1) for i in range(1, 20)]):
                boxes = []

                def lock(mu):
                    texture, face, level, out = (mu.reg_read(r) for r in (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8,
                                                                         X.UC_X86_REG_R9))
                    out2 = struct.unpack("<Q", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RSP) + 0x28, 8)))[0]
                    assert not u32(face) and not u32(level)
                    ctx.m.program_write(out, struct.pack("<I", row_pitch))
                    ctx.m.program_write(out2, struct.pack("<I", slice_pitch))
                    D.log_line(mu, f"{texture:#x}.LockBox 0x0 &out 0x0 {0x8000 if alt else 0:#x}")
                    return L.TEXELS + 0x40000 * ((texture - D.OBJECTS_AT) // 0x40)

                def dirty(mu):
                    texture = mu.reg_read(X.UC_X86_REG_RCX)
                    face, level, x, y, z, w, h, d = struct.unpack("<8I", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RDX), 32)))
                    assert not face and not level
                    boxes.append((x, y, z, w, h, d))
                    if alt:
                        box = struct.pack("<6I", x, y, x + w, y + h, z, z + d)
                        D.log_line(mu, f"{texture:#x}.AddDirtyBox [{box.hex()}]")

                def unlock(mu):
                    assert not u32(mu.reg_read(X.UC_X86_REG_R9)) & 0xFF, "all of the volume copied"
                    D.log_line(mu, f"{mu.reg_read(X.UC_X86_REG_RCX):#x}.UnlockBox 0x0")

                def update(mu):
                    D.log_line(mu, f"dev.UpdateTexture {u32(mu.reg_read(X.UC_X86_REG_RCX)):#x} {u32(mu.reg_read(X.UC_X86_REG_RDX)):#x}")
                    return 1
                case = {"args": [L.PATCHES, len(patches)], "setup": L.patch_world(alt, patches, row_pitch, slice_pitch)}
                fakes = {"Dvar_GetBool": L.fake_alt, "sub_1401B2930": L.light_grid_colors}
                layer = {"VkTexture_Lock": lock, "VkTexture_AddDirtyBox": dirty, "VkTexture_Unlock": unlock, "VkTexture_Update": update}
                assert compare(ctx, "RB_PatchModelLighting", case, fakes, layer) == "ok"
                assert boxes == [((i & 63) * 4, (i >> 6) * 4, 0, 4, 4, 4) for i, _, _ in patches], boxes
                done += 1
    assert done == 36, done


CHECKS = [check_creating_textures, check_load_texture, check_uploads, check_surface, check_making_buffers, check_locking_buffers,
          check_model_lighting]
