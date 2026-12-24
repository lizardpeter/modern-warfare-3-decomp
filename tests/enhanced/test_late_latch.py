"""P0043: the late latch's side on the game's thread (enhanced/client_mp/cl_latch.cpp), and the view's angles (B0049).

What the latch promises: the camera it gives for mouse counts that arrive late is the camera the game itself would have had with
those counts in the frame. Here, in the game's own terms (the pictures are tests/vulkan/engine/test_latch.cpp's):
- For random views, sensitivities, inversions and movements, CL_MouseMove takes a frame's counts, the game's own
  R_SetViewParmsForScene makes the scene's view, and the scene's parameters say how `d` more counts turn it: to the angles
  CL_MouseMove gives when the frame has those counts too, the pitch limit included; the counts they start from are the totals
  the raw input thread had when IN_Frame took them.
- The view the scene is culled with holds every corner of the view turned as far as the latch may turn it, has the scene's own
  camera and matrices that belong together; the view it is drawn with isn't touched.
- Where the camera isn't the mouse's to turn (a menu or the console has the mouse, frozen, prone, on a ladder, mantling, on a
  turret, dead, watching someone else, a demo, third person, strafing, no mouse look, a speed limit, no fresh input, a view that
  isn't the player's or another projection, r_lockPvs, the high resolution screenshot, r_lateLatch 0, no renderer to do it), the
  scene isn't latched and is culled as it always was.
- The view is made from the frame's own mouse movement, not from the last 5 ms command's (B0049), and the predicted state
  keeps its own angles; not where the mouse doesn't turn the view freely, nor when the game draws with Direct3D.
- The effects are culled one by one with side planes that hold every corner of the turned view too, and with the game's own
  while the latch is off.
- A sprite of an effect bolted to the player's own weapon that moves with it gets a run of the mesh of its own, its mark in front
  and a gap behind, through the game's own functions; every other sprite is drawn as the game does, the ones it left in the
  world (smoke) included.
- The three calls go through the loader's hooks.
"""
import math
import random
import struct

from unicorn import x86_const as X

import test_cl_input as tc
import test_mouse as tm
from harness import SCRATCH
from runtime_link import CALL_HOOKS, CALL_HOOK_SIZE
from test_mouse import F32, dll_static

PATCH = "P0043"
BUILDS = ["iw5mp_ship"]
SET_VIEW_PARMS = 0x1401F9820       # R_SetViewParmsForScene(refdef view, out)
SUBWINDOW = 0x14442EBA8            # the dvar it reads
CG, CL = 0x1405BD0B0, tc.CLIENTS
PS = CG
THIRD_PERSON, HI_RES_SHOT = CG + 0x6B214, 0x1444324F0
FRONT_END_DATA = 0x144440B80
DATA = 0x7000
DVARS = SCRATCH + 0xB0000
PARMS = SCRATCH + 0xC0000          # the drawn view, then the one culled with
MOUSE, SCENES = "s_mouse", "s_scenes"
SCENE_PARAMS = "<2i2f3f3f2f2i3f3I"  # CameraLatchParams
RAD = math.pi / 180


def matrix(raw, at):
    return [list(struct.unpack_from("<4f", raw, at + 16 * i)) for i in range(4)]


def times(a, b):
    return [[sum(a[i][k] * b[k][j] for k in range(4)) for j in range(4)] for i in range(4)]


def axis_of(pitch, yaw):
    sp, cp, sy, cy = math.sin(pitch * RAD), math.cos(pitch * RAD), math.sin(yaw * RAD), math.cos(yaw * RAD)
    return [cp * cy, cp * sy, -sp], [-sy, cy, 0.0], [sp * cy, sp * sy, cp]


def view_parms(ctx, pitch, yaw, tan, origin=(100.0, -200.0, 60.0)):
    """The game's own view for the angles."""
    refdef = struct.pack("<2f3f", *tan, *origin) + b"".join(struct.pack("<3f", *a) for a in axis_of(pitch, yaw)) + struct.pack("<f", 0)

    def setup(w):
        w.ptr(SUBWINDOW, DVARS + 0x400)
        w.write(DVARS + 0x410, struct.pack("<4f", 0, 1, 0, 1))
    got = ctx.m.call(SET_VIEW_PARMS, [refdef, bytes(0x150)], "void", setup)
    assert not isinstance(got[0], str), got[0]
    return got[1][1]


def replay(w, writes, at, size):
    """What one call left in the DLL's own memory, for the next."""
    for a, byte in writes.items():
        if at <= a < at + size:
            w.write(a, byte if isinstance(byte, bytes) else bytes([byte]))


def dvar(w, name, index, value):
    at = DVARS + 0x40 * index
    w.write(at + 0x10, value)
    w.ptr(dll_static(f"?{name}@@3PEBUdvar_t@@EB"), at)


def math_imports(ctx):
    def of(fn, size, kind):
        def model(m, mu):
            v, = struct.unpack("<" + kind, struct.pack("<Q", mu.reg_read(X.UC_X86_REG_XMM0) & ((1 << 64) - 1))[:size])
            v = fn(v) if math.isfinite(v) else math.nan  # (the models stay for the tests after these)
            mu.reg_write(X.UC_X86_REG_XMM0, int.from_bytes(struct.pack("<" + kind, v), "little"))
        return model, 0
    ctx.imports({f"api-ms-win-crt-math-l1-1-0.dll!{name}{suffix}": of(getattr(math, name), size, kind)
                 for name in ("sin", "cos", "floor") for suffix, size, kind in (("", 8, "d"), ("f", 4, "f"))})


class Case:
    def __init__(self, rng):
        self.sens = F32(rng.choice((1.5, rng.uniform(0.2, 8))))
        self.invert = rng.random() < 0.3
        self.delta = (rng.uniform(-60, 60), rng.uniform(-180, 180))
        pitch = rng.choice((84.0, -84.0, rng.uniform(-80, 80)))      # the player's, near the limits too
        self.angles = (F32(pitch - self.delta[0]), F32(rng.uniform(-179, 179)), 0.0)
        self.counts = rng.randrange(-120, 120), rng.randrange(-60, 60)
        self.taken = rng.randrange(-2**40, 2**40), rng.randrange(-2**33, 2**33)
        self.tan = rng.choice(((1.7044, 0.9587), (rng.uniform(0.2, 1.6), rng.uniform(0.15, 0.9))))


def mouse_move(ctx, case, counts, **changes):
    """CL_MouseMove with the frame's counts: (the view angles it leaves, what it wrote)."""
    fakes, _ = tm.hooks(ctx)
    tm.SENS["value"] = case.sens
    flags = changes.pop("pm_flags", 0)

    def extra(w):
        w.write(dll_static("s_rawTaken"), struct.pack("<2q", *case.taken))
        w.u32(CL + 0x14, flags)
    setup = tm.setup(tm.dvars(pitch=-0.022 if case.invert else 0.022, freelook=changes.pop("freelook", True)), dx=counts[0],
                     dy=counts[1], angles=case.angles, extra=extra, **changes)
    got = ctx.m.call(ctx.enhanced("CL_MouseMove"), [0, bytes(0x2C), ("f", 0.016)], "void", setup, fakes, {})
    assert not isinstance(got[0], str), got[0]
    return tm.angles_after(got[2], case.angles), got[2]


def player_angles(case, view):
    wrap = lambda a: a - 360.0 * math.floor(a / 360.0 + 0.5)
    return max(-85.0, min(85.0, wrap(view[0] + case.delta[0]))), wrap(view[1] + case.delta[1])


def player(w, case, view, **changes):
    """The predicted player at the newest command, looking where the mouse left the view."""
    c = dict(pm_type=0, pm_flags=0, link=0, command=5000, newest=5000, buttons=0, third=0)
    c.update(changes)
    w.u32(CL + 0x4B00, 77)
    w.write(CL + 0x3500 + 77 * 0x2C, struct.pack("<ii", c["newest"], c["buttons"]))
    w.write(CL + 0x34F4, struct.pack("<3f", *view, 0.0))
    w.write(PS, struct.pack("<iiii", c["command"], c["pm_type"], 0, c["pm_flags"]))
    w.write(PS + 0x60, struct.pack("<3f", *case.delta, 0.0))
    w.u32(PS + 0xF8, c["link"])
    w.u32(THIRD_PERSON, c["third"])


SCENE_DEFAULTS = dict(mode=2, goes=True, available=1, demo=0, hires=0, lock=False, test=0, renderer=True)


def render(ctx, case, view, writes, parms, scene=None, state=None):
    """Enhanced_GenerateSortedDrawSurfs after that CL_MouseMove: (mode, params, the view culled with, whether it is the
    one given, the drawn view)."""
    s = dict(SCENE_DEFAULTS, **(scene or {}))
    seen = {}

    def original(mu):
        dpvs = mu.reg_read(X.UC_X86_REG_R9)
        drawn = struct.unpack("<Q", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RSP) + 0x28, 8)))[0]
        seen.update(args=(mu.reg_read(X.UC_X86_REG_RCX) & 0xFFFFFFFF, mu.reg_read(X.UC_X86_REG_RDX) & 0xFFFFFFFF, mu.reg_read(X.UC_X86_REG_R8)),
                    dpvs=dpvs, culled=bytes(mu.mem_read(dpvs, 0x150)), drawn_at=drawn, drawn=bytes(mu.mem_read(drawn, 0x150)))

    def setup(w):
        player(w, case, view, **(state or {}))
        replay(w, writes, dll_static(MOUSE), 0x40)
        w.write(dll_static(MOUSE), bytes([s["goes"]]))
        w.ptr(FRONT_END_DATA, DATA)
        w.u32(HI_RES_SHOT, s["hires"])
        w.write(PARMS, parms)
        w.write(PARMS + 0x200, parms)
        if s["renderer"]:
            dvar(w, "r_lateLatch", 0, struct.pack("<i", s["mode"]))
            dvar(w, "r_lateLatchTest", 1, struct.pack("<i", s["test"]))
            dvar(w, "r_lateLatchTestYaw", 2, struct.pack("<f", 3.0))
            dvar(w, "r_lateLatchTestPitch", 3, struct.pack("<f", -2.0))
    fakes = ctx.hooks({"R_GenerateSortedDrawSurfs": original, "CL_Demo_IsPlaying": lambda mu: s["demo"],
                       "VkLatch_Available": lambda mu: s["available"]})
    culled = PARMS + (0x200 if s["lock"] else 0)
    got = ctx.m.call(ctx.enhanced("Enhanced_GenerateSortedDrawSurfs"), [0, 3, 0x1234, culled, PARMS], "void", setup, fakes, {})
    assert not isinstance(got[0], str), got[0]
    assert seen["args"] == (0, 3, 0x1234) and seen["drawn_at"] == PARMS and seen["drawn"] == parms, "the call's own arguments"
    scenes = dll_static(SCENES)
    raw = b"".join(bytes([got[2][scenes + i][0] if isinstance(got[2].get(scenes + i), bytes) else got[2].get(scenes + i, 0)])
                   for i in range(0x60))
    mode, = struct.unpack_from("<i", raw, 8)
    return mode, struct.unpack_from(SCENE_PARAMS, raw, 12), seen["culled"], seen["dpvs"] == culled


def check_the_latch_turns_as_the_game_would(ctx):
    math_imports(ctx)
    rng = random.Random(43)
    limited = 0
    for i in range(120):
        case = Case(rng)
        mode = rng.choice((1, 2))
        view, writes = mouse_move(ctx, case, case.counts)
        look = player_angles(case, view)
        parms = view_parms(ctx, *look, case.tan)
        got_mode, p, culled, same = render(ctx, case, view, writes, parms, {"mode": mode})
        assert got_mode == mode and not same, f"input {i}: mode {got_mode}, wanted {mode}"
        base, (yaw_per, pitch_per), up, (most, low, high), scale, a = p[0:2], p[2:4], p[4:7], p[7:10], p[10:12], p[14]
        assert base == tuple((t + 2**31) % 2**32 - 2**31 for t in case.taken), f"input {i}: starts from {base}, not {case.taken}"
        # d more counts: the game's angles with them in the frame
        d = rng.randrange(-60, 60), rng.randrange(-60, 60)
        more, _ = mouse_move(ctx, case, (case.counts[0] + d[0], case.counts[1] + d[1]))
        want = player_angles(case, more)
        yaw, pitch = d[0] * yaw_per / RAD, min(max((d[1] * pitch_per + p[16]) / RAD, low / RAD), high / RAD)
        turned = (want[1] - look[1] + 180) % 360 - 180
        assert abs(yaw - turned) < 2e-4 and abs(pitch - (want[0] - look[0])) < 2e-4, \
            f"input {i}: {d} counts turn {yaw}, {pitch}; the game {turned}, {want[0] - look[0]}"
        limited += abs(d[1] * pitch_per / RAD - pitch) > 0.01
        eye, projection = matrix(parms, 0), matrix(parms, 0x40)
        assert all(abs(u - v) < 1e-6 for u, v in zip(up, eye[2][:3])), f"input {i}: up {up}, not {eye[2]}"
        assert scale == (projection[0][0], projection[1][1]) and a == projection[2][2], f"input {i}: the projection's scales"
        # how far it may go, and that all of that was culled for
        fastest = max(abs(c) for c in case.counts) * case.sens * 0.0066
        assert abs(most / RAD - min(max(1.5, 1.5 + 2 * fastest), 0.21 / RAD)) < 1e-3, f"input {i}: at most {most / RAD} degrees"
        wide, vp = matrix(culled, 0x40), matrix(culled, 0x80)
        for turn in range(9):
            forward, left, upward = axis_of(look[0] + (turn // 3 - 1) * most / RAD, look[1] + (turn % 3 - 1) * most / RAD)
            for corner in range(4):
                point = [forward[k] + left[k] * case.tan[0] * (1 if corner & 1 else -1) + upward[k] * case.tan[1] * (1 if corner & 2 else -1)
                         for k in range(3)] + [0.0]
                clip = [sum(point[k] * vp[k][j] for k in range(4)) for j in range(4)]
                assert clip[3] > 0 and abs(clip[0]) <= clip[3] and abs(clip[1]) <= clip[3], f"input {i}: a corner isn't culled for: {clip}"
        assert culled[:0x40] == parms[:0x40] and culled[0x100:] == parms[0x100:], f"input {i}: the culling has another camera"
        assert wide[0][0] < projection[0][0] and wide[1][1] < projection[1][1] and wide[2:] == projection[2:], f"input {i}: {wide}"
        want_vp = times(eye, wide)
        assert all(abs(want_vp[r][c] - vp[r][c]) < 1e-5 for r in range(4) for c in range(4)), f"input {i}: view times projection"
        # from clip space to the world: the inverse, then the eye's place added
        moved = times(vp, matrix(culled, 0xC0))
        origin = struct.unpack_from("<3f", culled, 0x100)
        for r in range(4):
            expected = [float(r == c) for c in range(4)]
            if r == 3:
                expected[:3] = origin
            assert all(abs(moved[r][c] - expected[c]) < 2e-2 for c in range(4)), f"input {i}: the inverse, row {r}: {moved[r]}"
    assert limited > 3, "the pitch limit wasn't met"


def check_it_keeps_its_hands_off(ctx):
    math_imports(ctx)
    case = Case(random.Random(1))
    case.angles = (F32(10 - case.delta[0]), 20.0, 0.0)
    view, writes = mouse_move(ctx, case, case.counts)
    look = player_angles(case, view)
    parms = view_parms(ctx, *look, case.tan)
    ok = render(ctx, case, view, writes, parms)
    assert ok[0] == 2 and not ok[3], "the plain case isn't latched"

    def off(what, writes=writes, parms=parms, scene=None, state=None):
        mode, _, culled, same = render(ctx, case, view, writes, parms, scene, state)
        assert mode == 0 and same and culled == parms, f"{what}: latched (mode {mode})"
    off("r_lateLatch 0", scene={"mode": 0})
    off("the mouse is elsewhere", scene={"goes": False})
    off("no renderer to do it", scene={"available": 0})
    off("Direct3D", scene={"renderer": False})
    off("a demo", scene={"demo": 1})
    off("the high resolution screenshot", scene={"hires": 1})
    off("r_lockPvs", scene={"lock": True})
    off("no input since the last scene", writes={})
    for name, state in {"another command than predicted": {"command": 4990}, "linked": {"pm_type": 1}, "spectating": {"pm_type": 4},
                        "intermission": {"pm_type": 6}, "dead": {"pm_type": 8}, "prone": {"pm_flags": 1}, "mantling": {"pm_flags": 4},
                        "on a ladder": {"pm_flags": 8}, "frozen": {"pm_flags": 0x800}, "0x80000": {"pm_flags": 0x80000},
                        "a turret": {"link": 0x800}, "a vehicle": {"link": 0x200000}, "third person": {"third": 1},
                        "a command that isn't limited": {"buttons": 0x100000}}.items():
        off(name, state=state)
    for state in ({"pm_type": 2}, {"pm_type": 3}, {"pm_flags": 2}, {"link": 0x10}):
        assert render(ctx, case, view, writes, parms, state=state)[0] == 2, f"{state}: not latched"
    for what, change in {"strafing": dict(strafe=1), "no mouse look": dict(mlook=0, freelook=False), "a yaw limit": dict(caps=(0.0, 90.0)),
                         "a pitch limit": dict(caps=(90.0, 0.0)), "frozen": dict(pm_flags=0x800)}.items():
        off(what, writes=mouse_move(ctx, case, case.counts, **change)[1])
    off("another's eyes", parms=view_parms(ctx, look[0], look[1] + 13, case.tan))
    assert render(ctx, case, view, writes, view_parms(ctx, look[0] + 3, look[1] + 4, case.tan))[0] == 2, "a kick stops it"
    tilted = bytearray(parms)
    struct.pack_into("<f", tilted, 0x60, 0.25)  # a projection off its centre
    off("another projection", parms=bytes(tilted))
    # a frame that left its counts for the next (frame_msec 0): the last view's, still
    held = mouse_move(ctx, case, case.counts, frame=0)[1]
    fresh = dll_static(MOUSE) + 1  # (what is written is reported by eights, with the bytes around it)
    kept = dict(writes)
    kept[fresh] = held[fresh]
    assert render(ctx, case, view, kept, parms)[0] == 2, "a frame that held its counts isn't latched"
    # the check's own setting: by its angles, whatever the mouse does
    mode, p, _, _ = render(ctx, case, view, {}, parms, {"test": 1, "goes": False, "mode": 1})
    assert mode == 1 and abs(p[15] / RAD - 3) < 1e-5 and abs(p[16] / RAD + 2) < 1e-5 and p[2:4] == (0.0, 0.0), p


def check_the_view_has_the_frames_own_movement(ctx):
    """B0049: the predicted state's angles are the last 5 ms command's; the view is made from the frame's."""
    math_imports(ctx)
    rng = random.Random(49)
    for i in range(60):
        case = Case(rng)
        view = [F32(a) for a in case.angles[:2]]
        predicted = struct.pack("<3f", rng.uniform(-80, 80), rng.uniform(-180, 180), 0.0)
        for state, renderer, follows in (({}, True, True), ({}, False, False), ({"command": 4995}, True, False), ({"pm_flags": 1}, True, False),
                                         ({"link": 0x800}, True, False)):
            seen = []

            def setup(w):
                player(w, case, view, **state)
                w.write(PS + 0x158, predicted)
                w.write(CL + 0x3358, struct.pack("<i", 5000))
                if renderer:
                    dvar(w, "r_lateLatch", 0, struct.pack("<i", rng.choice((0, 2))))  # it isn't the latch's doing
                    dvar(w, "r_lateLatchTest", 1, struct.pack("<i", 0))
            fakes = ctx.hooks({"CalcViewValues": lambda mu: seen.append(struct.unpack("<3f", bytes(mu.mem_read(PS + 0x158, 12)))),
                               "CL_Demo_IsPlaying": lambda mu: 0, "CL_RenderTimeOffset": lambda mu: mu.reg_write(X.UC_X86_REG_XMM0, 0)})
            got = ctx.m.call(ctx.enhanced("Enhanced_CalcViewValues"), [0], "void", setup, fakes, {})
            assert not isinstance(got[0], str), got[0]
            want = player_angles(case, view) + (0.0,) if follows else struct.unpack("<3f", predicted)
            assert len(seen) == 1 and all(abs((a - b + 180) % 360 - 180) < 1e-4 for a, b in zip(seen[0], want)), \
                f"input {i}, {state}: the view from {seen}, not {want}"
            after = b"".join(bytes([got[2][PS + 0x158 + k][0] if isinstance(got[2].get(PS + 0x158 + k), bytes)
                                    else got[2].get(PS + 0x158 + k, predicted[k])]) for k in range(12))
            assert after == predicted, f"input {i}: the predicted state's angles were changed"


def check_effects_are_culled_as_wide(ctx):
    math_imports(ctx)
    rng = random.Random(7)
    for i in range(40):
        look, tan = (rng.uniform(-80, 80), rng.uniform(-180, 180)), (rng.uniform(0.3, 1.8), rng.uniform(0.2, 1.0))
        axes = axis_of(*look)
        refdef, view = bytes(0x100), struct.pack("<2f3f", *tan, 1.0, 2.0, 3.0) + b"".join(struct.pack("<3f", *a) for a in axes) + bytes(4)
        turn = rng.uniform(0, 0.1)

        def setup(w, mode):
            dvar(w, "r_lateLatch", 0, struct.pack("<i", mode))
            dvar(w, "r_lateLatchTest", 1, struct.pack("<i", 0))
            w.write(dll_static(MOUSE) + 0x14, struct.pack("<f", turn))
        fakes = ctx.hooks({"VkLatch_Available": lambda mu: 1})
        args = [refdef, view, ("f", 0.0), 0, bytes(0xB0)]
        own = ctx.m.call(ctx.original("FX_SetupCamera"), args, "void")[1][2]
        off = ctx.m.call(ctx.enhanced("Enhanced_FX_SetupCamera"), args, "void", lambda w: setup(w, 0), fakes, {})[1]
        on = ctx.m.call(ctx.enhanced("Enhanced_FX_SetupCamera"), args, "void", lambda w: setup(w, 2), fakes, {})[1]
        assert off[2] == own, f"input {i}: other planes with the latch off"
        assert on[1] == view, f"input {i}: the view itself was changed"
        assert on[2][:0x20] == own[:0x20] and on[2][0x60:] == own[0x60:], f"input {i}: more than the side planes changed"
        most = min(max(1.5 * RAD + 2 * turn, 1.5 * RAD), 0.21) / RAD
        planes = [struct.unpack_from("<4f", on[2], 0x20 + 16 * k) for k in range(4)]
        for t in range(9):
            forward, left, up = axis_of(look[0] + (t // 3 - 1) * most, look[1] + (t % 3 - 1) * most)
            for corner in range(4):
                d = [forward[k] + left[k] * tan[0] * (1 if corner & 1 else -1) + up[k] * tan[1] * (1 if corner & 2 else -1) for k in range(3)]
                assert all(sum(n * v for n, v in zip(plane, d)) > 0 for plane in planes), f"input {i}: a corner is culled"


FX = SCRATCH + 0xD0000   # the draw state, the system, its effect, bolts, the element's definition, the mesh
DRAW, SYSTEM, EFFECT, BOLTS, ELEM_DEF, GLOB = (FX + 0x400 * i for i in range(6))


def check_weapon_sprites_are_kept_apart(ctx):
    mark = struct.pack("<4H", 0xFFFF, 0x4C54, 0x4348, 0x5750)
    INDICES = ctx.m.heap  # the one buffer among the arguments (one more than the function takes), to have it back after
    for flags, bolt, handle, mode, limit, pending, apart in (
            (0x86, 2, 0x800, 2, 0x100, 6, True), (0x5000086, 2, 0x801, 1, 0x100, 0, True), (0xC0, 2, 0x800, 2, 0x100, 6, True),
            (0x46, 2, 0x800, 2, 0x100, 6, False), (0x86, 0xFF, 0, 2, 0x100, 6, False), (0x86, 2, 5, 2, 0x100, 6, False),
            (0x86, 2, 0xFFF, 2, 0x100, 6, False), (0x86, 2, 0x800, 0, 0x100, 6, False), (0x86, 2, 0x800, None, 0x100, 6, False),
            (0x86, 2, 0x800, 2, 0x12, 6, True)):
        log = []

        def element(mu):
            """FXIR_DrawElement's fake: six more indices, a run of its own when none is being gathered."""
            log.append(("element", mu.reg_read(X.UC_X86_REG_RDX), mu.reg_read(X.UC_X86_REG_R9) & 0xFFFF))
            used, = struct.unpack("<I", bytes(mu.mem_read(GLOB + 8, 4)))
            indices, count = struct.unpack("<QI", bytes(mu.mem_read(SYSTEM, 12)))
            mu.mem_write(INDICES + 2 * used, struct.pack("<6H", *range(6)))
            mu.mem_write(GLOB + 8, struct.pack("<I", used + 6))
            mu.mem_write(SYSTEM, struct.pack("<QI", indices if count else INDICES + 2 * used, count + 6))

        def surf(mu):
            rsp = mu.reg_read(X.UC_X86_REG_RSP)
            log.append(("run", (mu.reg_read(X.UC_X86_REG_R8) - INDICES) // 2, mu.reg_read(X.UC_X86_REG_R9) & 0xFFFFFFFF,
                        mu.reg_read(X.UC_X86_REG_RDX), struct.unpack("<Q", bytes(mu.mem_read(rsp + 0x28, 8)))[0]))

        def setup(w):
            w.write(DRAW, struct.pack("<5Q", SYSTEM, EFFECT, 0, 0, GLOB))
            w.write(SYSTEM, struct.pack("<QI4xQQ", INDICES if pending else 0, pending, 0x77 if pending else 0, 0x88 if pending else 0))
            w.ptr(SYSTEM + 0x20, EFFECT)
            w.ptr(SYSTEM + 0x30, BOLTS)
            w.write(EFFECT + 0x2A, bytes([bolt]))
            w.u32(BOLTS + 0x40, handle | 0x123000)
            w.u32(ELEM_DEF, flags)
            w.u32(GLOB + 8, pending)
            w.ptr(GLOB + 0x18, INDICES)
            w.u32(GLOB + 0x40, limit)
            if mode is not None:
                dvar(w, "r_lateLatch", 0, struct.pack("<i", mode))
        fakes = ctx.hooks({"FXIR_DrawElement": element, "FX_AddCodeSurf": surf, "R_WarnOncePerFrame": lambda mu: 0})
        got = ctx.m.call(ctx.enhanced("Enhanced_DrawSpriteElement"), [0, ELEM_DEF, 0x999, 0x1234, DRAW, b"\x07\x00" * 0x100], "void", setup, fakes, {})
        assert not isinstance(got[0], str), got[0]
        after = got[1][0]
        what = f"flags {flags:#x}, bolt {bolt:#x} to {handle:#x}, r_lateLatch {mode}"
        if not apart:
            assert log == [("element", ELEM_DEF, 0x1234)], f"{what}: {log}"
            continue
        at = pending + 4
        want = [("run", 0, 6, 0x77, 0x88)] * bool(pending) + [("element", ELEM_DEF, 0x1234)]
        if limit == 0x100:
            assert log == want + [("run", at, 6, 0, 0)], f"{what}: {log}"
            assert after[2 * pending:2 * at] == mark and after[2 * at + 12:2 * at + 20] == bytes(8), f"{what}: {after[:64].hex()}"
        else:
            assert log[:2] == want and log[2][:3] == ("run", at, 6), f"{what}, no room behind it: {log}"


def check_the_hooks_are_in_the_table(ctx):
    table = ctx.recon.exports["iw5_call_hooks"]
    rows = [struct.unpack("<QQ5s3x", bytes(ctx.m.mu.mem_read(table + 8 + CALL_HOOK_SIZE * i, CALL_HOOK_SIZE)))
            for i in range(struct.unpack("<Q", bytes(ctx.m.mu.mem_read(table, 8)))[0])]
    for hook, callee in (("Enhanced_GenerateSortedDrawSurfs", "R_GenerateSortedDrawSurfs"), ("Enhanced_FX_SetupCamera", "FX_SetupCamera"),
                         ("Enhanced_DrawSpriteElement", "FXIR_DrawElement")):
        h = next(h for h in CALL_HOOKS if h.hook == hook)
        base = ctx.original(callee) - h.callee
        found = [(target, original) for rva, target, original in rows if rva == h.site]
        assert found == [(ctx.enhanced(hook), struct.pack("<Bi", 0xE8, h.callee - (h.site + 5)))], f"{hook}: {found}"
        assert bytes(ctx.m.mu.mem_read(base + h.site, 5)) == found[0][1], f"{hook}: not a call to {callee}"


CHECKS = [check_the_latch_turns_as_the_game_would, check_it_keeps_its_hands_off, check_the_view_has_the_frames_own_movement,
          check_effects_are_culled_as_wide, check_weapon_sprites_are_kept_apart, check_the_hooks_are_in_the_table]
