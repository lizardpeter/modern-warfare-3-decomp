"""gfx_d3d/r_init.cpp: R_EnumDisplayModes (Store 1401DE9B0) on model adapters.

The IDirect3D9 is an object in OBJECTS whose vtable points GetAdapterModeCount, EnumAdapterModes and
GetAdapterMonitor at three import stubs the function never calls itself (the models below answer them). A scenario
in OBJECTS gives the monitor (GetMonitorInfoA's rectangle, or its failure and GetSystemMetrics' answer), the modes
the adapter reports (each may fail) and how many it claims. Every call is logged there with its arguments, and the
two Dvar_RegisterEnum calls by their arguments (their name lists are dx's, compared as globals), so both runs must report the same modes in the same order.
qsort is the CRT's: modelled by the order of the comparator each call uses (16-byte modes by width, height and rate;
ints by value). Inputs keep under 256 distinct refresh rates and inside dx.modeText (B0024).
"""
import random
import struct

from unicorn import x86_const as X

from harness import OBJECTS

rng = random.Random(1080)

D3D9, VTABLE = OBJECTS + 0x100, OBJECTS + 0x200
SCENARIO = OBJECTS + 0x1000   # u32 monitorOk, i32 left, top, right, bottom, cx, cy, u32 claimed, u32 count
MODES = SCENARIO + 0x40       # count * (u32 w, h, hz, fail)
LOG = OBJECTS + 0x8000        # u32 bytes used, then text lines
DX = 0x1444326B8
METHODS = {6: "kernel32.dll!IsDebuggerPresent", 7: "kernel32.dll!GetCurrentProcessId",
           15: "kernel32.dll!GetCurrentThreadId"}
ARGS = (X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9)
MONITOR = 0x7700


def arg(mu, i):
    return mu.reg_read(ARGS[i])


def stack_arg(mu, i):
    return struct.unpack("<Q", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RSP) + 8 * (i + 1), 8)))[0]


def u32(mu, va):
    return struct.unpack("<I", bytes(mu.mem_read(va, 4)))[0]


def i32(mu, va):
    return struct.unpack("<i", bytes(mu.mem_read(va, 4)))[0]


def log(m, mu, text):
    used = u32(mu, LOG)
    data = text.encode() + b"\n"
    m.program_write(LOG + 4 + used, data)
    m.program_write(LOG, struct.pack("<I", used + len(data)))


def ret(mu, v):
    mu.reg_write(X.UC_X86_REG_RAX, v & 0xFFFFFFFFFFFFFFFF)


def get_adapter_monitor(m, mu):
    log(m, mu, f"GetAdapterMonitor {arg(mu, 0) == D3D9} {arg(mu, 1)}")
    ret(mu, MONITOR)


def get_adapter_mode_count(m, mu):
    log(m, mu, f"GetAdapterModeCount {arg(mu, 0) == D3D9} {arg(mu, 1) & 0xFFFFFFFF} {arg(mu, 2) & 0xFFFFFFFF}")
    ret(mu, u32(mu, SCENARIO + 28))


def enum_adapter_modes(m, mu):
    index = arg(mu, 3) & 0xFFFFFFFF
    out = stack_arg(mu, 4)
    log(m, mu, f"EnumAdapterModes {arg(mu, 1) & 0xFFFFFFFF} {arg(mu, 2) & 0xFFFFFFFF} {index}")
    if index >= u32(mu, SCENARIO + 32):
        return ret(mu, 0x8876086C)  # D3DERR_INVALIDCALL
    w, h, hz, fail = struct.unpack("<4I", bytes(mu.mem_read(MODES + 16 * index, 16)))
    if fail:
        return ret(mu, 0x8876086C)
    m.program_write(out, struct.pack("<4I", w, h, hz, 0x16))
    ret(mu, 0)


def get_monitor_info(m, mu):
    assert arg(mu, 0) == MONITOR
    info = arg(mu, 1)
    log(m, mu, f"GetMonitorInfoA {u32(mu, info)}")
    if not u32(mu, SCENARIO):
        return ret(mu, 0)
    m.program_write(info + 4, bytes(mu.mem_read(SCENARIO + 4, 16)))
    ret(mu, 1)


def get_system_metrics(m, mu):
    which = arg(mu, 0) & 0xFFFFFFFF
    log(m, mu, f"GetSystemMetrics {which}")
    ret(mu, i32(mu, SCENARIO + 20 + 4 * which) if which < 2 else 0)


def qsort(m, mu):
    base, count, size = arg(mu, 0), arg(mu, 1), arg(mu, 2)
    assert size in (4, 16), size
    data = bytes(mu.mem_read(base, count * size))
    items = [data[i:i + size] for i in range(0, len(data), size)]
    items.sort(key=lambda b: struct.unpack("<3i", b[:12]) if size == 16 else struct.unpack("<i", b))
    m.program_write(base, b"".join(items))


def common_vsprintf(m, mu):
    buffer, fmt, args = arg(mu, 1), m.read_cstr(arg(mu, 3)).decode(), stack_arg(mu, 5)  # (.., locale, arglist)
    out, i, n = "", 0, 0
    while i < len(fmt):
        if fmt[i] == "%" and fmt[i + 1] == "i":
            out += str(struct.unpack("<i", bytes(mu.mem_read(args + 8 * n, 4)))[0])
            n += 1
            i += 2
        else:
            out += fmt[i]
            i += 1
    m.program_write(buffer, out.encode() + b"\0")
    ret(mu, len(out))


IMPORTS = {METHODS[6]: (get_adapter_mode_count, 0), METHODS[7]: (enum_adapter_modes, 0),
           METHODS[15]: (get_adapter_monitor, 0), "user32.dll!GetMonitorInfoA": (get_monitor_info, 0),
           "user32.dll!GetSystemMetrics": (get_system_metrics, 0),
           "api-ms-win-crt-utility-l1-1-0.dll!qsort": (qsort, 0),
           "api-ms-win-crt-stdio-l1-1-0.dll!__stdio_common_vsprintf": (common_vsprintf, 0)}


def va(mu):
    return 0


# The two Dvar_RegisterEnum calls are compared by their arguments; the lists they point at (dx's name tables and the
# names in dx.modeText) are the exe's globals, compared directly.
FAKES = {"Dvar_RegisterEnum": lambda mu: 0x5000, "va": va, "Sys_DirectXFatalError": lambda mu: 0}
OBSERVE = {"Dvar_RegisterEnum": "sqiis", "va": "sii", "Sys_DirectXFatalError": ""}


def scenario(modes, monitor=(0, 0, 1920, 1080), metrics=None, claimed=None, adapter=0, stale=True):
    """modes: (w, h, hz[, fail]); monitor: a rectangle, or None for GetMonitorInfoA failing (metrics then)."""
    def run(w):
        vt = struct.pack("<16Q", *[w.m.import_stub(METHODS[i]) if i in METHODS else 0 for i in range(16)])
        w.write(VTABLE, vt)
        w.write(D3D9, struct.pack("<Q", VTABLE))
        cx, cy = metrics or (0, 0)
        w.write(SCENARIO, struct.pack("<I4iiiII", 1 if monitor else 0, *(monitor or (0, 0, 0, 0)), cx, cy,
                                      len(modes) if claimed is None else claimed, len(modes)))
        w.write(MODES, b"".join(struct.pack("<4I", *(list(mo) + [0])[:4]) for mo in modes))
        w.write(LOG, bytes(4))
        w.ptr(DX, D3D9)
        w.u32(DX + 0x10, adapter)
        if stale:
            w.write(DX + 0x2C, b"\xCD" * 0x30)  # displayModeCount and the first modes: overwritten
    return {"args": [adapter], "setup": run}


COMMON = [(640, 480, 60), (800, 600, 60), (800, 600, 75), (1024, 768, 60), (1280, 720, 60), (1280, 1024, 75),
          (1600, 900, 60), (1920, 1080, 60), (1920, 1080, 144), (1920, 1080, 240), (2560, 1440, 165),
          (3840, 2160, 60)]


def random_modes(n, rates=None):
    sizes = [(640, 400), (640, 480), (720, 480), (800, 600), (1024, 768), (1152, 864), (1280, 720), (1280, 800),
             (1280, 960), (1366, 768), (1440, 900), (1600, 1200), (1680, 1050), (1920, 1080), (1920, 1200),
             (2560, 1080), (2560, 1440), (3440, 1440), (3840, 2160), (320, 240), (512, 384)]
    rates = rates or [0, 23, 24, 25, 29, 30, 50, 59, 60, 75, 85, 100, 119, 120, 144, 165, 240, 280, 360]
    return [(*rng.choice(sizes), rng.choice(rates), int(rng.random() < 0.05)) for _ in range(n)]


def inputs():
    out = [scenario(COMMON),
           scenario(list(reversed(COMMON)), monitor=(1920, 0, 4480, 1440)),        # second monitor: 2560x1440
           scenario(COMMON, monitor=None, metrics=(1280, 720)),
           scenario(COMMON, monitor=None, metrics=(0, 0)),
           scenario(COMMON, monitor=(0, 0, 1024, 600)),                           # no mode of that size
           scenario([(800, 600, 0), (800, 600, 60), (800, 600, 0)]),               # 0 Hz is 60
           scenario([(640, 400, 70), (320, 240, 60)]),                             # none valid
           scenario([]),
           scenario(COMMON, claimed=len(COMMON) + 3),                              # more claimed than there are
           scenario([(1920, 1080, 60, 1), (1920, 1080, 144), (1280, 720, 60, 1)]),
           scenario(COMMON + COMMON),                                              # every mode twice
           scenario(random_modes(300), adapter=1),                                 # past 256: the first 256 kept
           scenario([(1920 + i, 1080, 60) for i in range(255)] + [(3840, 2160, 240)]),
           scenario([(1920 + i, 1080, 60) for i in range(260)]),                   # the 4K 240 Hz mode is dropped
           scenario([(1920, 1080, 30 + i) for i in range(255)])]                   # 255 distinct rates
    for _ in range(50):
        out.append(scenario(random_modes(rng.randrange(1, 120)), monitor=rng.choice(
            [(0, 0, 1920, 1080), (0, 0, 2560, 1440), (-1280, 0, 0, 1024), None]), metrics=(1366, 768)))
    return out


CASES = [
    {"name": "R_EnumDisplayModes", "ret": "void", "builds": ["iw5mp_ship"], "imports": IMPORTS,
     "fakes": FAKES, "observe": OBSERVE, "inputs": inputs()},
]

