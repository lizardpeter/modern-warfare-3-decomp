"""P0034: the field of view in MW2019's units.

- CG_Fov43FromMW2019 is 2 atan(0.75 tan(fov / 2)) for MW2019's whole range (80 is 64.37 at 4:3, 120 is 104.82), and
  the default 119.26 is 104 at 4:3: cg_fov 65 x cg_fovScale 1.6, the earlier default view.
- CG_SyncFovScale registers cg_fovMW2019 once (archived, 60-120, default 119.26) and sets cg_fovScale to the 4:3 FOV /
  cg_fov with Dvar_SetFloat: 1.6 at the default and cg_fov 65, so hip fire is the setting at any cg_fov; clamped to
  cg_fovScale's 0.2-2; no set when it already holds that value; nothing before cg_fov and cg_fovScale exist.
- CL_RunOncePerClientFrame calls it once a frame.
"""
import math
import struct

from unicorn import x86_const as X

from test_mouse import dll_static
import test_render_time

BUILDS = ["iw5mp_ship"]
PATCH = "P0034"
CG_FOV, CG_FOV_SCALE = 0x1407E9568, 0x1407E9578
CALLS = []


def dvar_bytes(value):
    return b"\0" * 8 + struct.pack("<IBB2x", 0, 1, 0) + struct.pack("<f", value).ljust(16, b"\0")


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def want43(mw):
    return math.degrees(2 * math.atan(0.75 * math.tan(math.radians(mw) / 2)))


def check_conversion(ctx):
    for mw in (60.0, 80.0, 90.0, 100.0, 110.0, 119.262447, 120.0):
        got = ctx.m.call(ctx.enhanced("CG_Fov43FromMW2019"), [("d", mw)], "double", None, {}, {})[0]
        assert abs(got - want43(mw)) < 1e-9, (mw, got)
    assert abs(want43(80) - 64.37) < 0.01 and abs(want43(120) - 104.82) < 0.01
    assert abs(want43(f32(119.262447)) - 104.0) < 1e-5


def sync(ctx, mw, fov, scale, registered=True, exists=True):
    CALLS.clear()
    slot = dll_static("?cg_fovMW2019@@3PEBUdvar_t@@EB")  # a global: its mangled name
    state = {}

    def setup(w):
        state["mw"] = w.alloc(dvar_bytes(mw))
        w.ptr(slot, state["mw"] if registered else 0)
        w.ptr(CG_FOV, w.alloc(dvar_bytes(fov)) if exists else 0)
        w.ptr(CG_FOV_SCALE, w.alloc(dvar_bytes(scale)) if exists else 0)

    def register(mu):
        floats = [struct.unpack("<f", struct.pack("<I", mu.reg_read(r) & 0xFFFFFFFF))[0]
                  for r in (X.UC_X86_REG_XMM1, X.UC_X86_REG_XMM2, X.UC_X86_REG_XMM3)]
        flags = struct.unpack("<I", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RSP) + 8 * 5, 4)))[0]
        CALLS.append(("register", mu.reg_read(X.UC_X86_REG_RCX), floats, flags))
        return state["mw"]

    def set_float(mu):
        CALLS.append(("set", struct.unpack("<f", struct.pack("<I", mu.reg_read(X.UC_X86_REG_XMM1) & 0xFFFFFFFF))[0]))
        return 0
    fakes = ctx.hooks({"Dvar_RegisterFloat": register, "Dvar_SetFloat": set_float})
    r = ctx.m.call(ctx.enhanced("CG_SyncFovScale"), [], "void", setup, fakes, {})
    assert not isinstance(r[0], str), r[0]
    return r, [c for c in CALLS if c[0] == "set"], [c for c in CALLS if c[0] == "register"]


def check_scale_follows_the_setting(ctx):
    for mw, fov in ((119.262447, 65.0), (119.262447, 80.0), (80.0, 65.0), (60.0, 80.0), (120.0, 65.0), (100.0, 72.5)):
        _, sets, _ = sync(ctx, mw, fov, 1.0)
        want = f32(want43(f32(mw)) / f32(fov))
        assert len(sets) == 1 and abs(sets[0][1] - want) <= 1e-6 * want, (mw, fov, sets, want)
    _, sets, _ = sync(ctx, 119.262447, 65.0, 1.0)
    assert abs(sets[0][1] - 1.6) < 1e-6, sets
    _, sets, _ = sync(ctx, 120.0, 30.0, 1.0)      # past cg_fovScale's range: its maximum
    assert sets == [("set", 2.0)], sets
    _, sets, _ = sync(ctx, 60.0, 1000.0, 1.0)     # and its minimum
    assert [round(s, 6) for _, s in sets] == [0.2], sets


def check_set_only_on_change(ctx):
    scale = f32(want43(f32(90.0)) / f32(65.0))
    _, sets, _ = sync(ctx, 90.0, 65.0, scale)
    assert sets == [], sets


def check_registration(ctx):
    r, sets, regs = sync(ctx, 119.262447, 65.0, 1.6, registered=False)
    assert len(regs) == 1, regs
    name = ctx.m.read_cstr(regs[0][1])
    assert (name.decode() if isinstance(name, bytes) else name) == "cg_fovMW2019"
    assert regs[0][2] == [f32(119.262447), 60.0, 120.0] and regs[0][3] == 1, regs  # default, range, archived
    _, sets, regs = sync(ctx, 119.262447, 65.0, 1.6, registered=True)
    assert regs == [], regs
    _, sets, regs = sync(ctx, 119.262447, 65.0, 1.0, exists=False)
    assert sets == [], sets


def check_runs_every_frame(ctx):
    test_render_time.imports(ctx)
    calls = []
    fakes = ctx.hooks({"Live_Frame": lambda mu: 0, "R_SyncGpu": lambda mu: 0, "IN_Frame": lambda mu: 0,
                       "CG_SyncFovScale": lambda mu: calls.append(1) or 0})
    r = ctx.m.call(ctx.enhanced("CL_RunOncePerClientFrame"), [7, ("f", 1.0)], "void", None, fakes, {})
    assert not isinstance(r[0], str), r[0]
    assert calls == [1], calls


CHECKS = [check_conversion, check_scale_follows_the_setting, check_set_only_on_change, check_registration,
          check_runs_every_frame]
