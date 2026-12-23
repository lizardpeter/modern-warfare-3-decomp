"""The device's life, gfx_d3d/r_init.cpp and r_rendertarget.cpp: _com_error's destructor (Store 1401DDE10),
R_BeginRegistration (1401DDFB0), R_CheckLostDevice (1401DE2A0), R_CreateDeviceInternal (1401DE670), R_ErrorDescription
(1401DEDC0), R_InitGraphicsApi (1401DF000), sub_1401DF650, R_ReleaseForShutdownOrReset (1401DF730),
R_SetD3DPresentParameters (1401DF920), R_Shutdown (1401DFCC0), R_StoreDirect3DCaps (1401DFEB0), sub_1401E04D0,
sub_1401DDF80, R_GetDepthStencilFormat (1401F5BC0), R_InitShadowmapRenderTarget (1401F6250), R_InitRenderTargets
(1401F5E40) and R_ShutdownRenderTargets (1401F6360).

A fake IDirect3D9 beside fake_d3d9's device answers from lists of results in OBJECTS, one after the other (the last one
from then on). What a function calls that is rebuilt runs for real where that is small; the rest are logging fakes, so
the order of a reset's or shutdown's dozens of steps is compared. dx, vidConfig, gfxMetrics and rgp are in the image and
compared whole. Sys_DirectXFatalError and Com_Error return here, which shows what follows them.
"""
import random
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

DX = 0x1444326B8
D3D9, D3D9_VTABLE = D.OBJECTS + 0x1E0000, D.OBJECTS + 0x1E0100
ANSWERS = D.OBJECTS + 0x1E0200  # per method slot: u32 how many were given, then up to 31 answers
PARMS, D3DPP, TEXT, DVARS = D.OBJECTS + 0x1000, D.OBJECTS + 0x1100, D.OBJECTS + 0x1200, D.OBJECTS + 0x2000
E_FAIL, DEVICELOST, NOTRESET, NOTAVAILABLE = 0x80004005, 0x88760868, 0x88760869, 0x8876086A
P = D.log_printf
rng = random.Random(1937)

D3D9_METHODS = {2: ("Release", ""), 4: ("GetAdapterCount", ""), 8: ("GetAdapterDisplayMode", "io"),
                10: ("CheckDeviceFormat", "iiiiii"), 11: ("CheckDeviceMultiSampleType", "iiiiio"),
                12: ("CheckDepthStencilMatch", "iiiii"), 14: ("GetDeviceCaps", "iio"),
                15: ("GetAdapterMonitor", "i"), 16: ("CreateDevice", "iiqiPq")}


def write(va, data):
    D.STATE["machine"].program_write(va, data)


def next_answer(mu, slot):
    """The next of a method's answers (its last one again when they run out)."""
    at = ANSWERS + 0x80 * slot
    given = struct.unpack("<I", bytes(mu.mem_read(at, 4)))[0]
    answers = struct.unpack("<31I", bytes(mu.mem_read(at + 4, 124)))
    write(at, struct.pack("<I", given + 1))
    index = given
    while index > 0 and (index > 30 or answers[index] == 0xFEEDFACE):
        index -= 1
    return answers[index]


def make_d3d9(w, answers=None, out=None):
    """answers: {slot: results}; out: {slot: bytes}, what the method's out-parameter gets when the result isn't a
    failure."""
    m = w.m
    stubs = m.com_stubs("IDirect3D9", 17)
    w.write(D3D9_VTABLE, struct.pack("<17Q", *stubs))
    w.write(D3D9, struct.pack("<Q", D3D9_VTABLE) + bytes(8))
    for slot, (name, spec) in D3D9_METHODS.items():
        given = (answers or {}).get(slot, (0,))
        w.write(ANSWERS + 0x80 * slot, struct.pack("<32I", 0, *(list(given) + [0xFEEDFACE] * (31 - len(given)))))

        def method(mu, slot=slot, name=name, spec=spec):
            shown = []
            for i, kind in enumerate(spec):
                value = D._arg(mu, i)
                shown.append({"i": f"{value & 0xFFFFFFFF:#x}", "q": f"{value:#x}", "o": "&out"}.get(kind) or
                             bytes(mu.mem_read(value, 0x40)).hex())
            D.log_line(mu, f"d3d9.{name} " + " ".join(shown))
            result = next_answer(mu, slot)
            if "o" in spec and slot in (out or {}) and not result >> 31:
                write(D._arg(mu, spec.index("o")), out[slot])
            mu.reg_write(X.UC_X86_REG_RAX, result)
        m.on_import(f"IDirect3D9#{slot}", method)


def dvar(w, va, index, value):
    at = DVARS + 0x40 * index
    w.write(at, bytes(0x10) + struct.pack("<i", value) + bytes(0x20))
    w.write(va, struct.pack("<Q", at))


def device_world(w, count=40, create_result=0, models=None):
    D.make_device(w, models)
    objects = D.make_objects(w, count, create_result)
    w.write(DX, struct.pack("<QQi", D3D9, D.DEVICE, 1))
    return objects


FAKES = {"R_ErrorDescription": D.logged("R_ErrorDescription", "i", TEXT), "va": lambda mu: P(mu, "va", 0) or TEXT,
         "Com_Error": lambda mu: P(mu, "Com_Error", 1),
         "Sys_DirectXFatalError": D.logged("Sys_DirectXFatalError")}
SLEEP = {"kernel32.dll!Sleep": (lambda m, mu: D.log_line(mu, f"Sleep {mu.reg_read(X.UC_X86_REG_RCX):#x}"), 0)}
CASES = []


def case(name, inputs, ret="void", fakes=None, imports=None, **more):
    CASES.append({"name": name, "ret": ret, "builds": ["iw5mp_ship"], "fakes": fakes or {}, "imports": imports or {},
                  "inputs": inputs, **more})


# ---- errors as text. FormatMessageA hands out the texts of the input in turn (None: no memory or no such message);
# LocalAlloc the block at TEXT + 0x800 or null.
def format_message(m, mu):
    flags, source, message, language = (mu.reg_read(r) for r in (X.UC_X86_REG_RCX,) + D.REGS)
    size, arguments = (struct.unpack("<Q", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RSP) + o, 8)))[0]
                       for o in (0x30, 0x38))
    D.log_line(mu, f"FormatMessageA {flags:#x} {source:#x} {message & 0xFFFFFFFF:#x} {language & 0xFFFFFFFF:#x} "
                   f"{size & 0xFFFFFFFF:#x} {arguments:#x}")
    out = struct.unpack("<Q", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RSP) + 0x28, 8)))[0]
    turn = struct.unpack("<I", bytes(mu.mem_read(TEXT, 4)))[0]
    m.program_write(TEXT, struct.pack("<I", turn + 1))
    m.program_write(out, bytes(mu.mem_read(TEXT + 8 + 8 * turn, 8)))


def local_alloc(m, mu):
    D.log_line(mu, f"LocalAlloc {mu.reg_read(X.UC_X86_REG_RCX):#x} {mu.reg_read(X.UC_X86_REG_RDX):#x}")
    mu.reg_write(X.UC_X86_REG_RAX, struct.unpack("<Q", bytes(mu.mem_read(TEXT + 0x18, 8)))[0])


ERROR_IMPORTS = {"kernel32.dll!FormatMessageA": (format_message, 0), "kernel32.dll!LocalAlloc": (local_alloc, 0),
                 "kernel32.dll!LocalFree": (lambda m, mu: D.log_line(mu, f"LocalFree {mu.reg_read(X.UC_X86_REG_RCX):#x}"), 0)}


def error_world(first, second=None, memory=1):
    def run(w):
        D.make_device(w)
        w.write(0x144435CF0, b"what was there before" + bytes(0x20))
        for i, text in enumerate((first, second)):
            if text is not None:
                w.write(TEXT + 0x100 + 0x300 * i, text + b"\0")
        w.write(TEXT, struct.pack("<QQQQ", 0, TEXT + 0x100 if first is not None else 0,
                                  TEXT + 0x400 if second is not None else 0, TEXT + 0x800 if memory else 0))
    return run


def fake_sprintf(name, index):
    def fake(mu):
        P(mu, name, index)
        write(mu.reg_read(X.UC_X86_REG_RCX), b"formatted\0")
    return fake


case("R_ErrorDescription", [
    {"args": [0x8876086C], "setup": error_world(t)} for t in
    (b"Invalid call\r\n", b"Invalid call\n", b"Invalid call\r", b"\n", b"\r\n", b"x\n", b"", b"plain", b"y" * 0x2F0)]
    + [{"args": [hr], "setup": error_world(None, second, memory)}
       for hr in (0x80040200, 0x80040201, 0x800401FF, 0x8004FFFF, 0x80050000, 0x8876086C, 0, 0x7FFFFFFF)
       for second, memory in ((None, 1), (None, 0), (b"second\r\n", 0))],
    "cstr", {"sprintf_s": fake_sprintf("sprintf_s", 2), "Com_sprintf": fake_sprintf("Com_sprintf", 2)}, ERROR_IMPORTS)


def com_error_world(info, message):
    def run(w):
        D.make_device(w)
        objects = D.make_objects(w, 1)
        w.write(PARMS, struct.pack("<QqQQ", 1, 2, objects[0] if info else 0, TEXT if message else 0))
    return run


case("sub_1401DDE10", [{"args": [PARMS, flags], "setup": com_error_world(i, m)}
                       for i in (0, 1) for m in (0, 1) for flags in (0, 1, 2, 3)],
     "uint64", {"sub_14043AD38": D.logged("operator delete", "qq")}, ERROR_IMPORTS)


# ---- creating the device
def create_world(adapter, results, mode_result):
    def run(w):
        device_world(w)
        w.write(DX + 8, struct.pack("<Qi", 0, adapter))
        w.write(DX + 0x20, struct.pack("<ii", 11, 12))
        make_d3d9(w, {16: results, 8: (mode_result,)}, {8: struct.pack("<4I", 2560, 1440, 144, 22)})
        w.write(D3DPP, struct.pack("<16I", *range(100, 116)))
    return run


case("R_CreateDeviceInternal", [
    {"args": [0x1234567890, 0x46, D3DPP], "setup": create_world(a, r, m)}
    for a in (0, 1, 2) for m in (0, E_FAIL)
    for r in ((0,), (1,), (E_FAIL,) * 19 + (0,), (E_FAIL,) * 20 + (0,), (E_FAIL,) * 25 + (0,), (E_FAIL,))], "int",
    imports=SLEEP)


def present_world(samples, mode, results, levels, max_quality, vsync):
    def run(w):
        device_world(w)
        make_d3d9(w, {11: results}, {11: struct.pack("<I", levels)})
        dvar(w, 0x14442ED80, 0, max_quality)
        dvar(w, 0x14442ED78, 1, vsync)
        w.write(DX + 0x28, struct.pack("<I", 0x53))
        w.write(DX + 0x3550, struct.pack("<iiII", 77, 78, 79, 80))
        w.write(PARMS, struct.pack("<QiiiifHHiiiiii", 0xABCDEF, 144, mode, 5, 6, 1.5, 7, 8, 1280, 720, 1920, 1080,
                                   samples, 9))
        w.write(D3DPP, b"\x5A" * 0x48)
    return run


case("R_SetD3DPresentParameters", [
    {"args": [D3DPP, PARMS], "setup": present_world(s, mode, r, levels, q, v)}
    for s, r in ((-1, (0,)), (0, (0,)), (1, (0,)), (2, (0,)), (4, (0,)), (4, (NOTAVAILABLE, 0)), (8, (NOTAVAILABLE,) * 4 + (0,)),
                 (4, (NOTAVAILABLE,)))
    for mode in (0, 1, 2) for levels, q, v in ((1, 0, 0), (4, 2, 1), (4, 9, 0), (0, 5, 1), (3, 2, 0))])
case("R_GetDepthStencilFormat", [
    {"args": [fmt], "setup": (lambda a, b: lambda w: (device_world(w), make_d3d9(w, {10: (a,), 12: (b,)})))(a, b)}
    for fmt in (0x15, 0x16) for a in (0, 1, NOTAVAILABLE) for b in (0, 1, NOTAVAILABLE)], "uint")


# R_StoreDirect3DCaps: random capability words and the values its decisions turn on; the checks' answers in turn.
def caps_world(ps, vs, sizes, planes, aa, preference, formats, matches, caps_results=(0,), seed=0):
    caps = bytearray(random.Random(seed).randbytes(0x130))
    struct.pack_into("<II", caps, 0x58, *(s & 0xFFFFFFFF for s in sizes))
    struct.pack_into("<i", caps, 0xA4, planes)
    struct.pack_into("<I", caps, 0xC4, vs)
    struct.pack_into("<I", caps, 0xCC, ps)

    def run(w):
        device_world(w)
        make_d3d9(w, {14: caps_results, 10: formats, 12: matches}, {14: bytes(caps)})
        dvar(w, 0x14442EB58, 0, preference)
        dvar(w, 0x14442EB60, 1, 0)
        dvar(w, 0x14442ED88, 2, aa)
        w.write(0x14442F418, b"\xEE" * 0x24)
        w.write(0x144432690, b"\xEE" * 0x14)
    return run


CAPS_FAKES = dict(FAKES, Dvar_SetInt=D.logged("Dvar_SetInt", "qi"))
CAPS_INPUTS = [caps_world(0xFFFF0300, 0xFFFE0300, (8192, 8192), 8, 4, 1, (0,), (0,), seed=s) for s in range(24)]
CAPS_INPUTS += [caps_world(ps, vs, sizes, planes, 1, 0, (0,), (0,)) for ps, vs, sizes, planes in (
    (0xFFFF0104, 0xFFFE0200, (4096, 2048), 6), (0xFFFF0103, 0xFFFE02FF, (2048, 4096), 0),
    (0xFFFF0200, 0xFFFE0101, (-1, 5), -1), (0x00000104, 0x00000400, (5, -1), 5), (0xFFFF0204, 0xFFFE0301, (1, 1), 7))]
CAPS_INPUTS += [caps_world(0xFFFF0300, 0xFFFE0300, (1, 2), 1, aa, pref, f, m) for aa in (0, 1, 2)
                for pref in (0, 1, 2, 32, 33) for f, m in (((0,), (0,)), ((1,), (0,)))]
CAPS_INPUTS += [caps_world(0xFFFF0300, 0xFFFE0300, (1, 2), 1, 4, 1, f, m) for f, m in (
    ((NOTAVAILABLE,), (0,)), ((0,), (NOTAVAILABLE,)), ((0,), (NOTAVAILABLE, 0)), ((0,), (NOTAVAILABLE, 1, 0)),
    ((0,), (1, 1, 1, 0)), ((0, 0, 0, 1, 0), (0,)), ((1, 0, 1, 1, 1, 1, 0), (0,)), ((1, 1, 0, 1), (0, 1, 0, 0)))]
CAPS_INPUTS += [caps_world(0xFFFF0300, 0xFFFE0300, (1, 2), 1, 4, 1, (0,), (0,), r) for r in (
    (NOTAVAILABLE,) * 3 + (0,), (NOTAVAILABLE,) * 19 + (0,))]
case("R_StoreDirect3DCaps", [{"args": [a], "setup": s} for s in CAPS_INPUTS for a in (0, 2)],
     fakes=dict(CAPS_FAKES, sub_1401C2C00=D.logged("sub_1401C2C00", "", 1)), imports=SLEEP)
# no answer at all: the exit's fake returns, and both read the structure as the harness fills the stack (0xCC)
CASES[-1]["inputs"] += [{"args": [1], "setup": caps_world(0, 0, (1, 2), 1, 4, 1, (0,), (0,), (NOTAVAILABLE,))}]


def graphics_world(device, d3d9, created, adapters, monitors, monitor, dvars, tries, parms):
    """tries: how many windows fail before one works; parms: (hz, width, height) R_SetWndParms gives."""
    def run(w):
        device_world(w)
        make_d3d9(w, {4: (adapters,), 15: monitors})
        w.write(DX, struct.pack("<QQi", D3D9 if d3d9 else 0, D.DEVICE if device else 0, 9))
        for i, (va, value) in enumerate(zip((0x14442ED88, 0x14442EB50, 0x14442EB48, 0x14442EAF0), dvars)):
            dvar(w, va, i, value)
        w.write(TEXT, struct.pack("<QQiiii", D3D9 if created else 0, monitor, tries, *parms))
    return run


def text_word(offset, fmt="<Q"):
    return lambda mu: struct.unpack(fmt, bytes(mu.mem_read(TEXT + offset, struct.calcsize(fmt))))[0]


def direct3d_create(m, mu):
    D.log_line(mu, f"Direct3DCreate9 {mu.reg_read(X.UC_X86_REG_RCX) & 0xFFFFFFFF:#x}")
    mu.reg_write(X.UC_X86_REG_RAX, text_word(0)(mu))


def monitor_from_point(m, mu):
    D.log_line(mu, f"MonitorFromPoint {mu.reg_read(X.UC_X86_REG_RCX):#x} {mu.reg_read(X.UC_X86_REG_RDX):#x}")
    mu.reg_write(X.UC_X86_REG_RAX, text_word(8)(mu))


def fake_wnd_parms(mu):
    D.log_line(mu, "R_SetWndParms")
    hz, width, height = struct.unpack("<3i", bytes(mu.mem_read(TEXT + 0x14, 12)))
    write(mu.reg_read(X.UC_X86_REG_RCX), struct.pack("<QiiiifIiiiiii", 0, hz, 0, 0, 0, 0, 0, 0, 0, width, height, 0, 0))


def fake_hardware(mu):
    left = text_word(0x10, "<i")(mu)
    D.log_line(mu, "R_InitHardware [" + bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RCX), 0x38)).hex() + "]")
    write(TEXT + 0x10, struct.pack("<i", left - 1))
    return 0xFFFFFF00 | (left <= 0)


def fake_set_int(mu):
    at, value = mu.reg_read(X.UC_X86_REG_RCX), mu.reg_read(X.UC_X86_REG_RDX) & 0xFFFFFFFF
    D.log_line(mu, f"Dvar_SetInt {at:#x} {value:#x}")
    write(at + 0x10, struct.pack("<I", value))


def fake_get_int(mu):
    name = D.STATE["machine"].read_cstr(mu.reg_read(X.UC_X86_REG_RCX))
    D.log_line(mu, f"Dvar_GetInt {name!r}")
    return {b"vid_xpos": 0xFFFFFF38, b"vid_ypos": 300}[name]


GRAPHICS_FAKES = {**{n: D.logged(n) for n in ("R_InitImages", "Material_Init", "sub_1401E2310", "sub_1401D9440",
                                              "Sys_DirectXFatalError")},
                  "R_StoreDirect3DCaps": D.logged("R_StoreDirect3DCaps", "i"),
                  "R_EnumDisplayModes": D.logged("R_EnumDisplayModes", "i"), "R_SetWndParms": fake_wnd_parms,
                  "R_InitHardware": fake_hardware, "Dvar_SetInt": fake_set_int, "Dvar_GetInt": fake_get_int}
GRAPHICS = [graphics_world(d, 1, 1, 1, (0,), 0, (1, 0, 0, 0), 0, (60, 640, 480)) for d in (0, 1)]
GRAPHICS += [graphics_world(0, d, c, n, m, want, (1, 0, 0, 0), 0, (60, 640, 480)) for d, c in ((0, 0), (0, 1), (1, 0))
             for n, m, want in ((0, (5,), 5), (1, (5,), 5), (3, (4, 5, 6), 6), (3, (4, 5, 6), 0), (3, (5, 5, 7), 5),
                                (3, (0, 0, 0), 0), (2, (1, 2), 3))]
GRAPHICS += [graphics_world(0, 1, 0, 1, (5,), 5, dvars, tries, parms) for tries in (1, 2, 3, 5, 9, 14)
             for dvars, parms in (((4, 2, 3, 0), (144, 1920, 1080)), ((1, 2, 3, 0), (60, 1920, 1080)),
                                  ((0, 0, 2, 1), (61, 640, 481)), ((1, 3, 2, 2), (61, 641, 480)),
                                  ((1, 1, 1, 1), (60, 640, 480)), ((1, -1, -1, 1), (75, 800, 600)))]
case("R_InitGraphicsApi", [{"args": [], "setup": s} for s in GRAPHICS], fakes=GRAPHICS_FAKES,
     imports={"d3d9.dll!Direct3DCreate9": (direct3d_create, 0), "user32.dll!MonitorFromPoint": (monitor_from_point, 0)})


# ---- the swap frames. A query object answers GetData from its own list (how many S_FALSE, then what).
QUERY_WAITS = D.OBJECTS + 0x3000
GPU, FRONT, NEXT, RING = 0x14442F404, 0x144435C88, 0x144435C9C, 0x144435CA0


def query_methods(w, finish=None):
    def get_data(mu):
        index = struct.unpack("<I", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RCX) + 8, 4)))[0]
        waits, after, elsewhere = struct.unpack("<iIi", bytes(mu.mem_read(QUERY_WAITS + 12 * index, 12)))
        if elsewhere:  # the other thread moved the counter meanwhile
            write(GPU, struct.pack("<i", struct.unpack("<i", bytes(mu.mem_read(GPU, 4)))[0] + elsewhere))
            write(QUERY_WAITS + 12 * index + 8, struct.pack("<i", 0))
        if waits > 0:
            write(QUERY_WAITS + 12 * index, struct.pack("<i", waits - 1))
            return 1
        return after
    w.m.on_import("IDirect3DObject9#6", D._logger(w.m, "Issue", 1, None))
    w.m.on_import("IDirect3DObject9#7", D._logger(w.m, "GetData", 3, get_data))


def swap_world(gpu, issued, front, waits, missing=(), data=1):
    def run(w):
        objects = device_world(w, 16)
        query_methods(w)
        w.write(GPU, struct.pack("<i", gpu))
        w.write(NEXT, struct.pack("<i", issued))
        w.write(FRONT, struct.pack("<i", front))
        w.write(RING, struct.pack("<8Q", *(0 if i in missing else objects[i] for i in range(8))))
        for i in range(8):
            w.write(QUERY_WAITS + 12 * i, struct.pack("<iIi", *waits.get(i, (0, 0, 0))))
        w.write(0x144440B80, struct.pack("<Q", D.OBJECTS + 0x40000 if data else 0))
    return run


SWAPS = [swap_world(10, 10, 10, {}), swap_world(10, 13, 13, {}), swap_world(10, 13, 13, {3: (1, 0, 0)}),
         swap_world(10, 13, 14, {2: (0, DEVICELOST, 0), 3: (0, E_FAIL, 0)}), swap_world(6, 9, 9, {}, (7, 0)),
         swap_world(5, 8, 8, {5: (2, 0, 1), 6: (1, 0, 0)}), swap_world(5, 8, 8, {5: (0, 0, 1)}),
         swap_world(-2, 2, 2, {1: (3, 0, 0)}, (6,)), swap_world(0x7FFFFFFE, -0x7FFFFFFF, -0x7FFFFFFF, {}),
         swap_world(5, 9, 9, {6: (4, 0, 0)}, data=0), swap_world(5, 9, 11, {6: (2, 0, 0), 7: (1, 0, 0), 0: (1, 0, 0)})]
case("sub_1401E04D0", [{"args": [], "setup": s} for s in SWAPS])
case("sub_1401DF650", [{"args": [], "setup": s} for s in SWAPS], imports=SLEEP)
case("sub_1401DDF80", [{"args": [0xC0DE00000000 + i], "setup": swap_world(5, i, 9, {})} for i in (0, 7, 8, 13, -1)])


# ---- releasing, resetting, shutting down
def steps(*names, **results):
    return {n: D.logged(n, "", results.get(n)) for n in names}


FLUSH = steps("sub_1401FBB30", "sub_1401FBB40", "sub_1401B00F0", "sub_1401FBB80", "sub_1401E04D0")
RELEASE_FAKES = {**FLUSH, **steps("R_ShutdownRenderTargets", "R_ShutdownModelLighting", "sub_1401B97D0",
                                  "R_DestroyDynamicBuffers", "R_DestroyParticleCloudBuffer", "R_ShutdownRenderBuffers",
                                  "RB_FreeSunSpriteQueries", "RB_FreeOcclusionQueries"),
                 "sub_140202C80": D.logged("sub_140202C80", "i")}


def release_world(windows, minimal, event, mask, pixels):
    def run(w):
        objects = device_world(w)
        w.write(DX + 0x3570, struct.pack("<iiQQii", windows, 0, 0x77, objects[0], 640, 480))
        w.write(0x144435C48, struct.pack("<Q", objects[1] if event else 0))
        w.write(0x144435AF8, struct.pack("<32Q", *(objects[2 + i] if mask >> i & 1 else 0 for i in range(32))))
        w.write(0x14442F440, struct.pack("<Q", objects[35] if pixels else 0))
        w.write(0x14442F40C, bytes([minimal]))
        w.write(FRONT, struct.pack("<i", 41))
        w.write(GPU, struct.pack("<i", 39))
    return run


case("R_ReleaseForShutdownOrReset", [
    {"args": [5], "setup": release_world(windows, minimal, event, mask, pixels)} for windows in (-1, 0, 1)
    for minimal in (0, 1) for event in (0, 1) for mask, pixels in ((0, 0), (0xFFFFFFFF, 1), (0x80000001, 0))],
    fakes=RELEASE_FAKES)

RESET_FAKES = {**FLUSH, **FAKES,
               **steps("sub_14020AFB0", "sub_1401E8DE0", "sub_1401F5560", "sub_14010E490", "R_Cinematic_BeginLostDevice",
                       "sub_14010B840", "R_ResetModelLighting", "R_ReleaseLostImages", "sub_1401E68C0", "R_ReleaseWorld",
                       "RB_InitSceneViewport", "sub_140202B70", "R_ReloadWorld", "sub_1401E6A70", "R_ReloadLostImages",
                       "sub_14010BA90", "R_Cinematic_EndLostDevice", "RB_CalcSunSpriteSamples",
                       RB_CalcSunSpriteSamples=77),
               "Sys_IsMainThread": D.logged("Sys_IsMainThread", "", lambda mu: 0x5500 | mu.mem_read(TEXT, 1)[0]),
               "R_CreateForInitOrReset": D.logged("R_CreateForInitOrReset", "", lambda mu: 0x5500 | mu.mem_read(TEXT + 1, 1)[0]),
               "R_PopRemoteScreenUpdate": None, "R_PushRemoteScreenUpdate": D.logged("R_PushRemoteScreenUpdate", "i"),
               "R_ReleaseForShutdownOrReset": D.logged("R_ReleaseForShutdownOrReset", "i"),
               "R_InitCmdBufSourceState": D.logged("R_InitCmdBufSourceState", "qqi"),
               "sub_140200660": D.logged("sub_140200660", "q"), "R_InitCmdBufState": D.logged("R_InitCmdBufState", "q"),
               "R_SetRenderTargetSize": D.logged("R_SetRenderTargetSize", "qi"),
               "R_SetRenderTarget": D.logged("R_SetRenderTarget", "Pi")}


def fake_pop(mu):
    """The first call finds 3 remote screen updates, the next 1."""
    turn = mu.mem_read(TEXT + 2, 1)[0]
    D.log_line(mu, "R_PopRemoteScreenUpdate")
    write(TEXT + 2, bytes([turn + 1]))
    return (3, 1)[turn]


RESET_FAKES["R_PopRemoteScreenUpdate"] = fake_pop


def lost_world(device=1, lost=0, main=1, cooperative=(0,), reset=0, created=1, minimal=0, mode=0):
    def run(w):
        def test_cooperative(mu):
            turn = mu.mem_read(TEXT + 3, 1)[0]
            write(TEXT + 3, bytes([turn + 1]))
            return cooperative[min(turn, len(cooperative) - 1)]

        def reset_device(mu):
            D.log_line(mu, "Reset with " + bytes(mu.mem_read(D._arg(mu, 0), 0x40)).hex())
            return reset
        objects = device_world(w, 4, 0, {"TestCooperativeLevel": test_cooperative, "Reset": reset_device})
        w.m.on_import("IDirect3DDevice9#16", lambda mu: mu.reg_write(X.UC_X86_REG_RAX, reset_device(mu)))
        make_d3d9(w, {11: (NOTAVAILABLE, 0)}, {11: struct.pack("<I", 4)})
        w.write(DX + 8, struct.pack("<Q", D.DEVICE if device else 0))
        w.write(DX + 0x3568, bytes([lost, 1]))
        w.write(DX + 0x3570, struct.pack("<iiQQii", 1, 0, 0x7700000077, objects[0], 1600, 900))
        w.write(TEXT, bytes([main, created, 0, 0]))
        w.write(0x144432674, struct.pack("<i", 120))
        w.write(0x144432684, struct.pack("<i", mode))
        w.write(0x144431EEC, struct.pack("<i", 1234))
        w.write(0x14442F40C, bytes([minimal]))
        w.write(FRONT, struct.pack("<i", 41))
        w.write(GPU, struct.pack("<i", 39))
        dvar(w, 0x14442ED88, 0, 4)
        dvar(w, 0x14442ED80, 1, 9)
        dvar(w, 0x14442ED78, 2, 1)
    return run


LOST = [lost_world(0), lost_world(0, 1)]
LOST += [lost_world(1, lost, main, c) for lost in (0, 1) for main in (0, 1)
         for c in ((0,), (1,), (0x88760867,), (NOTAVAILABLE,), (DEVICELOST,), (NOTRESET,), (DEVICELOST, NOTRESET), (NOTRESET, 0),
                   (NOTRESET, DEVICELOST))]
LOST += [lost_world(1, 1, 1, (NOTRESET,), reset, created, minimal, mode) for reset in (0, 0x8876086C)
         for created in (0, 1) for minimal in (0, 1) for mode in (0, 1)]
case("R_CheckLostDevice", [{"args": [], "setup": s} for s in LOST], "bool", RESET_FAKES)

BEGIN_FAKES = {**steps("Swap_Init", "R_RegisterDvars", "R_RegisterCmds", "RB_InitBackendGlobalStructs", "R_WarnInit",
                       "R_InitDrawMethod", "R_InitGraphicsApi", "RB_RegisterBackendAssets", "R_InitWater",
                       "R_ReleaseThreadOwnership", "RB_FreeSunSpriteQueries"),
               "MatrixIdentity44": D.logged("MatrixIdentity44", "q", lambda mu: write(mu.reg_read(X.UC_X86_REG_RCX), b"\x01" * 0x40)),
               "RB_CalcSunSpriteSamples": D.logged("RB_CalcSunSpriteSamples", "", lambda mu: mu.mem_read(TEXT, 1)[0])}


def begin_world(minimal, lost, cooperative, samples):
    def run(w):
        device_world(w, 1, 0, {"TestCooperativeLevel": lambda mu: cooperative})
        w.write(0x144431D80, b"\x33" * 0x8B0)
        w.write(0x14442F500, b"\x44" * 0x2580)
        w.write(0x144431A80, b"\x55" * 0x300)
        w.write(0x14418F140, b"\x66" * 0x20)
        w.write(0x144432660, bytes(range(1, 0x45)))
        w.write(0x14442F40C, bytes([minimal]))
        w.write(DX + 0x3568, bytes([lost]))
        w.write(DX + 0x3558, struct.pack("<I", 55))
        w.write(TEXT, bytes([samples]))
    return run


case("R_BeginRegistration", [{"args": [PARMS], "setup": begin_world(m, lost, c, s)} for m in (0, 1) for lost in (0, 1)
                             for c in (0, DEVICELOST, NOTRESET, NOTAVAILABLE) for s in (0, 200)], fakes=BEGIN_FAKES)

SHUTDOWN_FAKES = {**steps("sub_1401F5560", "sub_1401B4A10", "sub_1401C1930", "R_ResetModelLighting", "sub_1401E8DE0",
                          "sub_1400CFC30", "sub_14026C910", "sub_14010E220", "sub_1401C4140", "sub_1401F54B0",
                          "sub_1401DD380", "R_UnregisterCmds"),
                  "R_ClearAllStreamSources": D.logged("R_ClearAllStreamSources", "q"),
                  "sub_140202BD0": D.logged("sub_140202BD0", "i"), "DB_LoadXAssets": D.logged("DB_LoadXAssets", "Pii"),
                  "R_ReleaseForShutdownOrReset": D.logged("R_ReleaseForShutdownOrReset", "i")}
WORLD_POINTERS = (0x144431BB0, 0x144432630, 0x144432638, 0x144432640, 0x144432648, 0x144432650)


def shutdown_world(device, lost, d3d9, windows, is_window):
    def run(w):
        device_world(w)
        make_d3d9(w)
        w.write(DX, struct.pack("<QQi", D3D9 if d3d9 else 0, D.DEVICE if device else 0, 9))
        w.write(DX + 0x3568, bytes([lost]))
        w.write(DX + 0x3570, struct.pack("<iiQQii", windows, 0, 0x7700000077, 0, 1600, 900))
        w.write(0x14418F100, b"\x11" * 0x40)
        for i, va in enumerate(WORLD_POINTERS):
            w.write(va, struct.pack("<Q", 0x9900 + i))
        w.write(0x14442F43C, struct.pack("<i", 4))
        w.write(0x14442F449, b"\x01")
        w.write(TEXT, bytes([is_window]))
    return run


def window_call(name, result):
    def run(m, mu):
        D.log_line(mu, f"{name} {mu.reg_read(X.UC_X86_REG_RCX):#x}")
        mu.reg_write(X.UC_X86_REG_RAX, result(mu))
    return run, 0


case("R_Shutdown", [{"args": [destroy], "setup": shutdown_world(d, lost, d9, n, i)} for destroy in (0, 1, 2)
                    for d, d9 in ((0, 0), (0, 1), (1, 1)) for lost in (0, 1) for n, i in ((0, 0), (1, 0), (1, 1))],
     fakes=SHUTDOWN_FAKES,
     imports={"user32.dll!IsWindow": window_call("IsWindow", lambda mu: mu.mem_read(TEXT, 1)[0]),
              "user32.dll!DestroyWindow": window_call("DestroyWindow", lambda mu: 1)})


# ---- render targets. GetDesc gives the back buffer's format; the images and their surfaces are the device's objects.
TARGETS = 0x144760E00


def target_format(mu):
    write(D._arg(mu, 0), struct.pack("<8I", 0x16, 1, 1, 0, 0, 0, 640, 480))
    return 0


def targets_world(minimal=0, floatz=0, ssao=0, sizes=(1280, 720, 1920, 1080), failures=None, swap_chain=0, samples=0,
                  shadow_type=2, surface=1):
    def run(w):
        def out_object(index, slot, result):
            def give(mu):
                if not result:
                    write(D._arg(mu, slot), struct.pack("<Q", D.OBJECTS_AT + 0x40 * index))
                return result
            return give
        device_world(w, 62, failures or 0)
        w.m.on_import("IDirect3DDevice9#14", D._logger(w.m, "GetSwapChain", 1, out_object(60, 1, swap_chain)))
        w.m.on_import("IDirect3DDevice9#18", D._logger(w.m, "GetBackBuffer", 4, out_object(61, 3, 0)))
        w.m.on_import("IDirect3DObject9#12", D._logger(w.m, "GetDesc", 1, target_format))
        w.write(0x144432660, struct.pack("<4i2H", *sizes, 1024, 2048))
        w.write(0x14442F40C, bytes([minimal]))
        w.write(0x14442F428, struct.pack("<IIi", 0x4B, 0x4C4C554E, shadow_type))
        w.write(DX + 0x28, struct.pack("<I", 0x53))
        w.write(DX + 0x3550, struct.pack("<ii", samples, 2 if samples else 0))
        w.write(0x14442ECA0, struct.pack("<Q", w.alloc(bytes(0x10) + b"\x01" + bytes(0x40))))
        dvar(w, 0x14442EE38, 0, floatz)
        dvar(w, 0x1441909C0, 1, ssao)
        w.write(TARGETS, bytes(rng_targets))
    return run


rng_targets = bytes(0x1E0)
TARGET_FAKES = {**FAKES, "Sys_TempPriorityAtLeastNormalBegin": D.logged("priority begin"),
                "Sys_TempPriorityAtLeastNormalEnd": D.logged("priority end")}
case("R_InitRenderTargets", [
    {"args": [], "setup": targets_world(*o)} for o in
    [(m, f, s) for m in (0, 1) for f in (0, 1) for s in (0, 1)]
    + [(0, 1, 2, (1, 1, 1, 1)), (0, 0, 1, (0, 0, 0, -5)), (0, 0, 0, (1280, 720, 0x10001, 0x10000)),
       (0, 1, 1, (1280, 720, 1920, 1080), None, 0x8876086C), (0, 1, 1, (1280, 720, 1920, 1080), {0: E_FAIL}),
       (0, 1, 1, (1280, 720, 1920, 1080), None, 0, 4), (0, 1, 1, (1280, 720, 1920, 1080), None, 0, 0, 3)]],
     fakes=TARGET_FAKES)
case("R_InitShadowmapRenderTarget", [
    {"args": [i, 0xABCD0000 | size, 0x12340000 | tiles, TARGETS + 0x20 * (10 + i)],
     "setup": targets_world(shadow_type=t, failures=f)}
    for i in (0, 1) for t in (2, 3, 0) for size, tiles in ((1024, 2), (2048, 4), (0x8000, 3), (0xFFFF, 0xFFFF))
    for f in (None, {1: E_FAIL})], fakes=TARGET_FAKES)


def shutdown_targets_world(seed):
    choose = random.Random(seed)
    table = [[choose.random() < 0.7 for _ in range(3)] for _ in range(15)]

    def run(w):
        objects = device_world(w, 60)
        for i, (image, color, depth) in enumerate(table):
            at = D.OBJECTS + 0x4000 + 0x28 * i
            w.write(at, struct.pack("<QQii", objects[i] if i % 5 else 0, 0, 100 + i, 200 + i) + bytes(0x10))
            w.write(TARGETS + 0x20 * i, struct.pack("<QQQII", at if image else 0, objects[15 + i] if color else 0,
                                                    objects[30 + i] if depth else 0, i, i))
        w.write(TARGETS + 0x1E0, b"\x77" * 0x20)
        w.write(DX + 0x3560, struct.pack("<Q", objects[50]))
    return run


case("R_ShutdownRenderTargets", [{"args": [], "setup": shutdown_targets_world(s)} for s in range(12)])
