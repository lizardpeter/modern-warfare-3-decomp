"""P0031 (B0024, B0025): every usable display mode offered, the names bounded.

On the differential test's model adapters (tests/differential/test_r_modes.py):
- where the original's limits don't bite (all modes 640x480 or larger, at most 256 of them), r_mode's and
  r_displayRefresh's names and defaults are the original's;
- a monitor reporting 260 sizes before its own 3840x2160 at 240 Hz: the original drops it, here it's offered and is
  r_mode's default, and 240 Hz is offered;
- sizes below 640x480 and duplicates don't use up the 256 slots;
- more than 256 usable modes: every mode of the monitor's own size is kept, then the highest rates;
- 256 distinct rates: all offered, nothing written past the list;
- names that don't fit in dx.modeText end the list there; nothing is written past it;
- without an IDirect3D9 (the Vulkan renderer) the modes Windows gives for the monitor at vid_xpos, vid_ypos make the same
  names and defaults as the same modes from Direct3D, but the highest rate the monitor has at its own size for
  r_displayRefresh's default.
"""
import random
import struct

from unicorn import x86_const as X

import test_r_modes as T

BUILDS = ["iw5mp_ship"]
PATCH = "P0031"
DX_END = 0x1444326B8 + 0x2040 + 5120
REGISTERED = []
rng = random.Random(144)


def register(mu):
    def cstr(va):
        return bytes(mu.mem_read(va, 64)).split(b"\0")[0].decode()
    name = cstr(mu.reg_read(X.UC_X86_REG_RCX))
    table, names = mu.reg_read(X.UC_X86_REG_RDX), []
    while True:
        p = struct.unpack("<Q", bytes(mu.mem_read(table + 8 * len(names), 8)))[0]
        if not p:
            break
        names.append(cstr(p))
    REGISTERED.append((name, names, mu.reg_read(X.UC_X86_REG_R8) & 0xFFFFFFFF))
    return 0x5000


def enum(ctx, fn, inp):
    ctx.imports({k: (f, n) for k, (f, n) in T.IMPORTS.items()})
    REGISTERED.clear()
    fakes = ctx.hooks({"Dvar_RegisterEnum": register, "va": T.va, "Sys_DirectXFatalError": lambda mu: 0})
    r = ctx.m.call(fn, inp["args"], "void", inp["setup"], fakes, {})
    assert not isinstance(r[0], str), r[0]
    assert all(not (DX_END <= va < DX_END + 0x100) for va in r[2]), "written past dx.modeText"
    modes, rates = (REGISTERED[0][1], REGISTERED[0][2]), (REGISTERED[1][1], REGISTERED[1][2])
    assert [x[0] for x in REGISTERED] == ["r_mode", "r_displayRefresh"], REGISTERED
    return modes, rates


def check_same_as_original_within_its_limits(ctx):
    for _ in range(40):
        sizes = rng.sample([(640, 480), (800, 600), (1024, 768), (1280, 720), (1366, 768), (1600, 900),
                            (1920, 1080), (1920, 1200), (2560, 1440), (3440, 1440), (3840, 2160)], rng.randrange(1, 11))
        rates = rng.sample([24, 50, 59, 60, 75, 100, 120, 144, 165, 240, 0], rng.randrange(1, 6))
        modes = list({(w, h, r) for w, h in sizes for r in rates if not (r == 0 and 60 in rates)})
        rng.shuffle(modes)
        inp = T.scenario(modes, monitor=rng.choice([(0, 0, 1920, 1080), (0, 0, 2560, 1440), None]),
                         metrics=(1366, 768))
        want = enum(ctx, ctx.original("R_EnumDisplayModes"), inp)
        got = enum(ctx, ctx.enhanced("R_EnumDisplayModes"), inp)
        assert got == want, (modes, want, got)


def check_monitors_own_mode_past_256(ctx):
    modes = [(1920 + i, 1080, 60) for i in range(260)] + [(3840, 2160, 60), (3840, 2160, 240)]
    inp = T.scenario(modes, monitor=(0, 0, 3840, 2160))
    (orig_modes, _), (orig_rates, _) = enum(ctx, ctx.original("R_EnumDisplayModes"), inp)
    assert "3840x2160" not in orig_modes and "240 Hz" not in orig_rates  # B0025
    (names, default), (rates, _) = enum(ctx, ctx.enhanced("R_EnumDisplayModes"), inp)
    assert names[default] == "3840x2160" and "240 Hz" in rates, (names[default], rates)
    assert len(names) == 255  # 254 of the 1920-wide sizes, and the monitor's


def check_small_and_duplicate_modes_take_no_slot(ctx):
    modes = [(320, 240, 60)] * 200 + [(640, 400, 70)] * 50 + T.COMMON * 3 + [(5120, 2880, 120)]
    inp = T.scenario(modes, monitor=(0, 0, 1920, 1080))
    (orig_modes, _), _ = enum(ctx, ctx.original("R_EnumDisplayModes"), inp)
    assert "5120x2880" not in orig_modes  # B0025
    (names, default), (rates, rate_default) = enum(ctx, ctx.enhanced("R_EnumDisplayModes"), inp)
    assert names == ["640x480", "800x600", "1024x768", "1280x720", "1280x1024", "1600x900", "1920x1080",
                     "2560x1440", "3840x2160", "5120x2880"], names
    assert names[default] == "1920x1080" and rates[rate_default] == "60 Hz", (default, rates)
    assert "70 Hz" not in rates  # only 640x400 had it


def check_highest_rates_kept_past_256(ctx):
    sizes = [(640 + 8 * i, 480 + 8 * i) for i in range(40)]
    modes = [(w, h, r) for w, h in sizes for r in (60, 75, 100, 120, 144, 165, 200, 240)]  # 320
    modes += [(1920, 1080, r) for r in (24, 30)]
    inp = T.scenario(modes, monitor=(0, 0, 1920, 1080))
    (names, default), (rates, _) = enum(ctx, ctx.enhanced("R_EnumDisplayModes"), inp)
    assert names[default] == "1920x1080" and "24 Hz" in rates and "30 Hz" in rates, (names[default], rates)
    assert "240 Hz" in rates and "60 Hz" not in rates, rates  # 322 modes: the lowest rates go first


def check_256_rates(ctx):
    inp = T.scenario([(1920, 1080, 30 + i) for i in range(256)])
    _, (rates, default) = enum(ctx, ctx.enhanced("R_EnumDisplayModes"), inp)
    assert len(rates) == 256 and rates[0] == "30 Hz" and rates[default] == "60 Hz", (len(rates), default)


def check_names_bounded(ctx):
    modes = [(2000000000 - i, 2000000000, 60) for i in range(256)]  # 22 bytes a name: past 5120
    inp = T.scenario(modes, monitor=None, metrics=(0, 0))
    (names, _), (rates, _) = enum(ctx, ctx.enhanced("R_EnumDisplayModes"), inp)
    assert len(names) == 232 and rates == ["60 Hz"], (len(names), rates)  # 232 * 22 bytes, then 6 of the 16 left


def check_windows_modes(ctx):
    VARS = T.OBJECTS + 0x40000

    def monitor_from_point(m, mu):
        point = T.arg(mu, 0)
        assert (point & 0xFFFFFFFF, point >> 32, T.arg(mu, 1) & 0xFFFFFFFF) == (2000, 0xFFFFFFF6, 1), hex(point)  # -10
        T.ret(mu, T.MONITOR)

    def monitor_info(m, mu):
        info = T.arg(mu, 1)
        if T.u32(mu, info) == 72:  # MONITORINFOEXA: the device's name too
            m.program_write(info + 40, b"\\\\.\\DISPLAY2\0")
            return T.ret(mu, 1)
        T.get_monitor_info(m, mu)

    def display_settings(m, mu):
        assert m.read_cstr(T.arg(mu, 0)) == b"\\\\.\\DISPLAY2"
        index, out = T.arg(mu, 1) & 0xFFFFFFFF, T.arg(mu, 2)
        assert struct.unpack("<H", bytes(mu.mem_read(out + 36, 2)))[0] == 156
        if index >= 2 * T.u32(mu, T.SCENARIO + 32):
            return T.ret(mu, 0)
        w, h, hz, _ = struct.unpack("<4I", bytes(mu.mem_read(T.MODES + 16 * (index // 2), 16)))
        # each mode with 32 bits a pixel, and one more with 16 that Direct3D's X8R8G8B8 list wouldn't have
        bits = 16 if index & 1 else 32
        m.program_write(out + 104, struct.pack("<5I", bits, w + (index & 1), h, 0, hz))
        T.ret(mu, 1)

    def find_var(mu):
        name = bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RCX), 9)).split(b"\0")[0]
        return {b"vid_xpos": VARS, b"vid_ypos": VARS + 0x100}[name]

    imports = {**T.IMPORTS, "user32.dll!GetMonitorInfoA": (monitor_info, 0),
               "user32.dll!MonitorFromPoint": (monitor_from_point, 0),
               "user32.dll!EnumDisplaySettingsA": (display_settings, 0)}
    for modes in (T.COMMON + [(1920, 1080, 1), (1366, 768, 0)], T.random_modes(120),
                  [(1920 + i, 1080, 60) for i in range(260)] + [(3840, 2160, 240)]):
        modes = [m[:3] for m in modes]
        # Direct3D reports the default rate as 0, Windows as 0 or 1
        want = enum(ctx, ctx.enhanced("R_EnumDisplayModes"),
                    T.scenario([(w, h, 0 if hz == 1 else hz) for w, h, hz in modes], monitor=(0, 0, 3840, 2160)))
        inp = T.scenario(modes, monitor=(0, 0, 3840, 2160))

        def setup(w, inner=inp["setup"]):
            inner(w)
            w.ptr(T.DX, 0)
            w.write(VARS + 0x10, struct.pack("<i", 2000))
            w.write(VARS + 0x110, struct.pack("<i", -10))
        ctx.imports(imports)
        REGISTERED.clear()
        fakes = ctx.hooks({"Dvar_RegisterEnum": register, "va": T.va, "Sys_DirectXFatalError": lambda mu: 0,
                           "Dvar_FindMalleableVar": find_var})
        r = ctx.m.call(ctx.enhanced("R_EnumDisplayModes"), [0], "void", setup, fakes, {})
        assert not isinstance(r[0], str), r[0]
        got = tuple((names, default) for _, names, default in REGISTERED)
        (_, native_rate), native = want[1], [hz if hz > 1 else 60 for w, h, hz in modes if (w, h) == (3840, 2160)]
        if native:
            native_rate = max(native_rate, want[1][0].index(f"{max(native)} Hz"))
        assert got == (want[0], (want[1][0], native_rate)), (got, want)


CHECKS = [check_same_as_original_within_its_limits, check_monitors_own_mode_past_256,
          check_small_and_duplicate_modes_take_no_slot, check_highest_rates_kept_past_256, check_256_rates,
          check_names_bounded, check_windows_modes]
