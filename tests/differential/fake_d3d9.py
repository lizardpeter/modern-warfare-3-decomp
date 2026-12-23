"""A fake IDirect3DDevice9 for the differential tests of the Direct3D boundary (docs/vulkan.md).

make_device(w) builds a device at DEVICE (a fixed address in OBJECTS, so a case can pass it as an argument) whose
vtable slots are the harness's COM stubs
(Machine.com_stubs): every method the code under test calls is logged, in call order, as a text line with its integer
arguments (as many as the method takes; float arguments travel as their bits, as Direct3D 9's DWORD states do), into
LOG in the OBJECTS region, which the harness compares between the original and the reconstruction. The `this` pointer
is logged as `dev` when it is the fake device. The shader constant setters also log the values of the registers they
set, and
DrawPrimitiveUP logs its vertices' bytes instead of their address, as the methods in POINTED do with the structure
they're given (viewports, rectangles). Every method returns S_OK unless the test gives a model for it.
"""
import re
import struct

from unicorn import x86_const as X

from harness import OBJECTS

METHODS = [("QueryInterface", 2), ("AddRef", 0), ("Release", 0), ("TestCooperativeLevel", 0),
    ("GetAvailableTextureMem", 0), ("EvictManagedResources", 0), ("GetDirect3D", 1), ("GetDeviceCaps", 1),
    ("GetDisplayMode", 2), ("GetCreationParameters", 1), ("SetCursorProperties", 3), ("SetCursorPosition", 3),
    ("ShowCursor", 1), ("CreateAdditionalSwapChain", 2), ("GetSwapChain", 2), ("GetNumberOfSwapChains", 0),
    ("Reset", 1), ("Present", 4), ("GetBackBuffer", 4), ("GetRasterStatus", 2), ("SetDialogBoxMode", 1),
    ("SetGammaRamp", 3), ("GetGammaRamp", 2), ("CreateTexture", 8), ("CreateVolumeTexture", 9),
    ("CreateCubeTexture", 7), ("CreateVertexBuffer", 6), ("CreateIndexBuffer", 6), ("CreateRenderTarget", 8),
    ("CreateDepthStencilSurface", 8), ("UpdateSurface", 4), ("UpdateTexture", 2), ("GetRenderTargetData", 2),
    ("GetFrontBufferData", 2), ("StretchRect", 5), ("ColorFill", 3), ("CreateOffscreenPlainSurface", 6),
    ("SetRenderTarget", 2), ("GetRenderTarget", 2), ("SetDepthStencilSurface", 1), ("GetDepthStencilSurface", 1),
    ("BeginScene", 0), ("EndScene", 0), ("Clear", 6), ("SetTransform", 2), ("GetTransform", 2),
    ("MultiplyTransform", 2), ("SetViewport", 1), ("GetViewport", 1), ("SetMaterial", 1), ("GetMaterial", 1),
    ("SetLight", 2), ("GetLight", 2), ("LightEnable", 2), ("GetLightEnable", 2), ("SetClipPlane", 2),
    ("GetClipPlane", 2), ("SetRenderState", 2), ("GetRenderState", 2), ("CreateStateBlock", 2),
    ("BeginStateBlock", 0), ("EndStateBlock", 1), ("SetClipStatus", 1), ("GetClipStatus", 1), ("GetTexture", 2),
    ("SetTexture", 2), ("GetTextureStageState", 3), ("SetTextureStageState", 3), ("GetSamplerState", 3),
    ("SetSamplerState", 3), ("ValidateDevice", 1), ("SetPaletteEntries", 2), ("GetPaletteEntries", 2),
    ("SetCurrentTexturePalette", 1), ("GetCurrentTexturePalette", 1), ("SetScissorRect", 1), ("GetScissorRect", 1),
    ("SetSoftwareVertexProcessing", 1), ("GetSoftwareVertexProcessing", 0), ("SetNPatchMode", 1),
    ("GetNPatchMode", 0), ("DrawPrimitive", 3), ("DrawIndexedPrimitive", 6), ("DrawPrimitiveUP", 4),
    ("DrawIndexedPrimitiveUP", 8), ("ProcessVertices", 6), ("CreateVertexDeclaration", 2),
    ("SetVertexDeclaration", 1), ("GetVertexDeclaration", 1), ("SetFVF", 1), ("GetFVF", 1),
    ("CreateVertexShader", 2), ("SetVertexShader", 1), ("GetVertexShader", 1), ("SetVertexShaderConstantF", 3),
    ("GetVertexShaderConstantF", 3), ("SetVertexShaderConstantI", 3), ("GetVertexShaderConstantI", 3),
    ("SetVertexShaderConstantB", 3), ("GetVertexShaderConstantB", 3), ("SetStreamSource", 4),
    ("GetStreamSource", 4), ("SetStreamSourceFreq", 2), ("GetStreamSourceFreq", 2), ("SetIndices", 1),
    ("GetIndices", 1), ("CreatePixelShader", 2), ("SetPixelShader", 1), ("GetPixelShader", 1),
    ("SetPixelShaderConstantF", 3), ("GetPixelShaderConstantF", 3), ("SetPixelShaderConstantI", 3),
    ("GetPixelShaderConstantI", 3), ("SetPixelShaderConstantB", 3), ("GetPixelShaderConstantB", 3),
    ("DrawRectPatch", 3), ("DrawTriPatch", 3), ("DeletePatch", 1), ("CreateQuery", 2)]
assert len(METHODS) == 119 and METHODS[57][0] == "SetRenderState"
LOG = OBJECTS + 0x100000
LOG_SIZE = 0x40000
DEVICE = OBJECTS + 0x1F0000    # the fake device, at a fixed address a case can pass as an argument
VTABLE = DEVICE + 0x100
REGS = (X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9)
STATE = {}
# Methods' out-parameters: (argument indexes after `this`).
OUT_ARGS = {"Lock": (2,), "CreateVertexBuffer": (4, 5), "CreateIndexBuffer": (4, 5), "GetBackBuffer": (3,), "GetSurfaceLevel": (1,), "LockRect": (0,),
            "GetRenderTargetData": (), "CreateQuery": (1,), "GetData": (0,), "LockBox": (1,), "GetLevelDesc": (1,), "GetDesc": (0,)}
# Methods taking structures by pointer: (argument index after `this`, size), then more pairs when there are more.
POINTED = {"SetViewport": (0, 24), "SetScissorRect": (0, 16), "SetTransform": (1, 64), "SetMaterial": (0, 68),
           "SetLight": (1, 104), "SetClipPlane": (1, 16), "SetGammaRamp": (2, 1536),
           "StretchRect": (1, 16, 3, 16), "Clear": (1, 16), "AddDirtyBox": (0, 24)}
# Shader constant setters: dwords per register (Direct3D 9's bool registers are one BOOL each).
CONSTANT_SETTERS = {"SetVertexShaderConstantF": 4, "SetVertexShaderConstantI": 4, "SetVertexShaderConstantB": 1,
                    "SetPixelShaderConstantF": 4, "SetPixelShaderConstantI": 4, "SetPixelShaderConstantB": 1}


def _arg(mu, i):
    """Argument i after `this` (0-based): RDX, R8, R9, then the stack."""
    if i < 3:
        return mu.reg_read(REGS[i])
    return struct.unpack("<Q", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RSP) + 8 * (i + 2), 8)))[0]


def _vertex_count(primitive_type, count):
    """Vertices a D3DPRIMITIVETYPE draw of `count` primitives reads."""
    return {1: count, 2: 2 * count, 3: count + 1, 4: 3 * count, 5: count + 2, 6: count + 2}.get(primitive_type, 0)


def _logger(m, name, arity, model):
    def run(mu):
        this = mu.reg_read(X.UC_X86_REG_RCX)
        who = "dev" if this == STATE.get("device") else f"{this:#x}"
        args = " ".join(f"{_arg(mu, i) & 0xFFFFFFFF:#x}" for i in range(arity))
        if name in OUT_ARGS:  # where a result goes (often the stack): not compared, only that it was given
            parts = args.split(" ")
            for index in OUT_ARGS[name]:
                parts[index] = "&out" if _arg(mu, index) else "null"
            args = " ".join(parts)
        if name in POINTED:  # a structure passed by pointer (often on the stack): log its bytes, not its address
            parts = args.split(" ")
            for index, size in zip(POINTED[name][::2], POINTED[name][1::2]):
                where = _arg(mu, index)
                parts[index] = "[" + (bytes(mu.mem_read(where, size)).hex() if where else "null") + "]"
            args = " ".join(parts)
        if name == "CreateVertexDeclaration":  # the elements up to D3DDECL_END, not where they were (the stack)
            elements, where = [], _arg(mu, 0)
            while not elements or elements[-1][:4] != "ff00":
                assert len(elements) < 65, "no D3DDECL_END"
                elements.append(bytes(mu.mem_read(where + 8 * len(elements), 8)).hex())
            args = "[" + " ".join(elements) + "] &out"
        if name == "DrawPrimitiveUP":  # (type, count, data, stride): the vertices, not where they were (often the stack)
            ptype, count, data, stride = (_arg(mu, i) & 0xFFFFFFFF if i != 2 else _arg(mu, i) for i in range(4))
            vertices = _vertex_count(ptype, count)
            assert vertices * stride <= 0x10000, "DrawPrimitiveUP size"
            raw = bytes(mu.mem_read(data, vertices * stride))
            args = f"{ptype:#x} {count:#x} [{raw.hex()}] {stride:#x}"
        if name in CONSTANT_SETTERS:  # (start, data, count): log the registers' values, not only where they were
            data, count = _arg(mu, 1), _arg(mu, 2) & 0xFFFFFFFF
            assert count <= 256, f"{name} count {count}"
            words = struct.unpack(f"<{count * CONSTANT_SETTERS[name]}I", bytes(mu.mem_read(data, 4 * count * CONSTANT_SETTERS[name])))
            args += " [" + " ".join(f"{w:#x}" for w in words) + "]"
        line = f"{who}.{name} {args}\n".encode()
        used = struct.unpack("<I", bytes(mu.mem_read(LOG, 4)))[0]
        assert used + len(line) < LOG_SIZE, "fake device log full"
        m.program_write(LOG + 4 + used, line)
        m.program_write(LOG, struct.pack("<I", used + len(line)))
        mu.reg_write(X.UC_X86_REG_RAX, (model(mu) if model else 0) & 0xFFFFFFFFFFFFFFFF)
    return run


def make_device(w, models=None):
    """The fake device's address; models: {method name: fn(mu) -> HRESULT} for methods that must answer."""
    m = w.m
    stubs = m.com_stubs("IDirect3DDevice9", len(METHODS))
    w.write(VTABLE, struct.pack(f"<{len(METHODS)}Q", *stubs))
    w.write(DEVICE, struct.pack("<Q", VTABLE) + bytes(56))
    device = STATE["device"] = DEVICE
    STATE["machine"] = m
    w.write(LOG, bytes(4))
    for slot, (name, arity) in enumerate(METHODS):
        m.on_import(f"IDirect3DDevice9#{slot}", _logger(m, name, arity, (models or {}).get(name)))
    return device


def log_line(mu, text):
    """Adds a line to the compared log, in call order with the device's calls (for a test's fakes)."""
    m, line = STATE["machine"], (text + "\n").encode()
    used = struct.unpack("<I", bytes(mu.mem_read(LOG, 4)))[0]
    assert used + len(line) < LOG_SIZE, "fake device log full"
    m.program_write(LOG + 4 + used, line)
    m.program_write(LOG, struct.pack("<I", used + len(line)))


def logged(name, spec="", result=None):
    """A fake that logs a call with its arguments, one letter each: i 32 bits, b a byte, w 16 bits, q 64 bits, f a
    float's bits, s a string, P a pointer whose 16 bytes are logged
    (a structure on the stack), Q one whose 8 are, x left out. result: what
    it returns, or a function of mu that gives it."""
    regs = (X.UC_X86_REG_RCX,) + REGS
    xmms = (X.UC_X86_REG_XMM0, X.UC_X86_REG_XMM1, X.UC_X86_REG_XMM2, X.UC_X86_REG_XMM3)
    masks = {"i": 0xFFFFFFFF, "f": 0xFFFFFFFF, "b": 0xFF, "w": 0xFFFF, "q": 0xFFFFFFFFFFFFFFFF}

    def fake(mu):
        shown = []
        for i, kind in enumerate(spec):
            if i < 4:
                value = mu.reg_read((xmms if kind == "f" else regs)[i])
            else:
                value = struct.unpack("<Q", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RSP) + 8 * (i + 1), 8)))[0]
            if kind == "s":
                shown.append(repr(STATE["machine"].read_cstr(value)))
            elif kind == "Q":
                shown.append(f"[{struct.unpack('<Q', bytes(mu.mem_read(value, 8)))[0]:#x}]")
            elif kind == "P":
                shown.append("[" + (bytes(mu.mem_read(value, 16)).hex() if value else "null") + "]")
            elif kind != "x":
                shown.append(f"{value & masks[kind]:#x}")
        log_line(mu, " ".join([name] + shown))
        return result(mu) if callable(result) else result
    return fake


def log_printf(mu, name, format_index):
    """Logs a variadic call by its format: the integer arguments before the format, the format, then each argument as
    its conversion reads it (%s as the string, the others as 32 bits). All of them are in the integer registers and
    on the stack, as Windows passes them; no caller here formats floats."""
    regs = (X.UC_X86_REG_RCX,) + REGS
    args = lambda i: (mu.reg_read(regs[i]) if i < 4 else
                      struct.unpack("<Q", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RSP) + 8 * (i + 1), 8)))[0])

    def text(va):
        out = b""
        while not out.endswith(b"\0"):
            out += bytes(mu.mem_read(va + len(out), 1))
        return out[:-1].decode("latin1")

    fmt = text(args(format_index))
    shown = [f"{args(i) & 0xFFFFFFFF:#x}" for i in range(format_index)] + [repr(fmt)]
    for i, conversion in enumerate(re.findall(r"%[-+ #0-9.]*([a-zA-Z])", fmt)):
        value = args(format_index + 1 + i)
        shown.append(repr(text(value)) if conversion == "s" else f"{value & 0xFFFFFFFF:#x}")
    log_line(mu, f"{name} " + " ".join(shown))


def log_pointed(name, size):
    """A fake for a function taking a structure by pointer in RCX: logs the structure's bytes (it's often a copy on
    the stack, at a different address in the reconstruction)."""
    def fake(mu):
        log_line(mu, f"{name} [{bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RCX), size)).hex()}]")
    return fake


# IDirect3DVertexBuffer9 and IDirect3DIndexBuffer9 share a layout: IDirect3DResource9's methods, then Lock, Unlock
# and GetDesc.
BUFFER_METHODS = [("QueryInterface", 2), ("AddRef", 0), ("Release", 0), ("GetDevice", 1), ("SetPrivateData", 4),
                  ("GetPrivateData", 3), ("FreePrivateData", 1), ("SetPriority", 1), ("GetPriority", 0),
                  ("PreLoad", 0), ("GetType", 0), ("Lock", 4), ("Unlock", 0), ("GetDesc", 1)]
BUFFERS = OBJECTS + 0x1F8000       # the fake buffer objects (0x40 bytes each)
BUFFER_MEMORY = OBJECTS + 0x150000  # their contents, in compared memory (0x8000 bytes each)
BUFFER_SIZE = 0x8000


def make_buffers(w, count, lock_result=0, create_result=0, memory=BUFFER_MEMORY, size_each=BUFFER_SIZE):
    """`count` fake vertex/index buffers; buffer i is at BUFFERS + 0x40 * i with its contents at
    memory + size_each * i. Lock(offset, size, &data, flags) is logged and gives the contents at offset
    (checked against the size), or fails with lock_result; Unlock is logged. Returns the buffers' addresses."""
    m = w.m
    stubs = m.com_stubs("IDirect3DBuffer9", len(BUFFER_METHODS))
    vtable = BUFFERS - 0x100
    w.write(vtable, struct.pack(f"<{len(BUFFER_METHODS)}Q", *stubs))
    out = []
    for i in range(count):
        w.write(BUFFERS + 0x40 * i, struct.pack("<Q", vtable) + struct.pack("<I", i) + bytes(0x34))
        out.append(BUFFERS + 0x40 * i)

    def lock(mu):
        this = mu.reg_read(X.UC_X86_REG_RCX)
        index = struct.unpack("<I", bytes(mu.mem_read(this + 8, 4)))[0]
        offset, size, where = _arg(mu, 0) & 0xFFFFFFFF, _arg(mu, 1) & 0xFFFFFFFF, _arg(mu, 2)
        assert offset + size <= size_each, f"Lock past the fake buffer: {offset:#x}+{size:#x}"
        if lock_result:
            return lock_result
        m.program_write(where, struct.pack("<Q", memory + size_each * index + offset))
        return 0

    for slot, (name, arity) in enumerate(BUFFER_METHODS):
        model = lock if name == "Lock" else None
        m.on_import(f"IDirect3DBuffer9#{slot}", _logger(m, name, arity, model))

    # The device's CreateVertexBuffer and CreateIndexBuffer hand these buffers out in order (or fail with
    # create_result, leaving the out-parameter alone).
    handed = [0]

    def create(mu):
        if create_result:
            return create_result
        assert handed[0] < count, "the fake device ran out of buffers"
        m.program_write(_arg(mu, 4), struct.pack("<Q", out[handed[0]]))
        handed[0] += 1
        return 0

    for slot, (name, arity) in enumerate(METHODS):
        if name in ("CreateVertexBuffer", "CreateIndexBuffer"):
            m.on_import(f"IDirect3DDevice9#{slot}", _logger(m, name, arity, create))
    return out


# Other COM objects the device hands out (queries, textures, surfaces, shaders, declarations): their methods are
# logged by slot (QueryInterface, AddRef and Release by name), each taking up to four arguments.
OBJECTS_AT = OBJECTS + 0x1FA000  # 0x40 bytes each
OBJECT_SLOTS = 32
CREATORS = {"CreateQuery": 1, "CreateTexture": 6, "CreateVolumeTexture": 7, "CreateCubeTexture": 5,
            "CreateRenderTarget": 6, "CreateDepthStencilSurface": 6, "CreateOffscreenPlainSurface": 4,
            "CreateVertexShader": 1, "CreatePixelShader": 1, "CreateVertexDeclaration": 1}


def make_objects(w, count, create_result=0, locks=None):
    """`count` fake objects at OBJECTS_AT + 0x40 * i, handed out in order by the device's Create* methods (the
    out-parameter's index after `this` is in CREATORS), or every creation fails with create_result (a dictionary:
    only the creations it numbers, from 0). locks: {object index: (address, row pitch, slice pitch)}, what a surface's
    LockRect and a volume texture's LockBox give for that object. Returns the objects."""
    m = w.m
    stubs = m.com_stubs("IDirect3DObject9", OBJECT_SLOTS)
    vtable = OBJECTS_AT - 0x100
    w.write(vtable, struct.pack(f"<{OBJECT_SLOTS}Q", *stubs))
    out = [OBJECTS_AT + 0x40 * i for i in range(count)]
    for i, o in enumerate(out):
        w.write(o, struct.pack("<QI", vtable, i) + bytes(0x34))
    names = {0: ("QueryInterface", 2), 1: ("AddRef", 0), 2: ("Release", 0),
             17: ("GetLevelDesc", 2),  # the textures'
             12: ("GetDesc", 1),  # IDirect3DSurface9's
             18: ("GetSurfaceLevel", 2),  # IDirect3DTexture9's: the out-parameter gets the next object
             13: ("LockRect", 3), 14: ("UnlockRect", 0),  # IDirect3DSurface9's
             19: ("LockBox", 4), 20: ("UnlockBox", 1), 21: ("AddDirtyBox", 1)}  # IDirect3DVolumeTexture9's
    handed, made = [0], [0]

    def locked(mu):
        this = mu.reg_read(X.UC_X86_REG_RCX)
        return (locks or {}).get(struct.unpack("<I", bytes(mu.mem_read(this + 8, 4)))[0])

    def lock_rect(mu):
        if locked(mu):
            address, row_pitch, _ = locked(mu)
            m.program_write(_arg(mu, 0), struct.pack("<i", row_pitch))
            m.program_write(_arg(mu, 0) + 8, struct.pack("<Q", address))
        return 0

    def lock_box(mu):
        if locked(mu):
            address, row_pitch, slice_pitch = locked(mu)
            m.program_write(_arg(mu, 1), struct.pack("<iiQ", row_pitch, slice_pitch, address))
        return 0

    def surface_level(mu):
        assert handed[0] < count, "the fake device ran out of objects"
        m.program_write(_arg(mu, 1), struct.pack("<Q", out[handed[0]]))
        handed[0] += 1
        return 0

    for slot in range(OBJECT_SLOTS):
        name, arity = names.get(slot, (f"method{slot}", 4))
        m.on_import(f"IDirect3DObject9#{slot}", _logger(m, name, arity,
                                                             {18: surface_level, 13: lock_rect, 19: lock_box}.get(slot)))

    def create_at(index):
        def create(mu):
            made[0] += 1
            result = create_result.get(made[0] - 1, 0) if isinstance(create_result, dict) else create_result
            if result:
                return result
            assert handed[0] < count, "the fake device ran out of objects"
            m.program_write(_arg(mu, index), struct.pack("<Q", out[handed[0]]))
            handed[0] += 1
            return 0
        return create

    for slot, (name, arity) in enumerate(METHODS):
        if name in CREATORS:
            m.on_import(f"IDirect3DDevice9#{slot}", _logger(m, name, arity, create_at(CREATORS[name])))
            OUT_ARGS.setdefault(name, (CREATORS[name],))
    return out


def calls(mu_or_bytes):
    """The logged lines (for enhanced tests that read the log after a call)."""
    data = mu_or_bytes
    used = struct.unpack_from("<I", data, 0)[0]
    return data[4:4 + used].decode().splitlines()
