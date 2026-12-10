"""P0040 (B0034): the viewmodel's movement on a fixed 5 ms grid.

BG_CalculateWeaponMovement is faked as a nonlinear spring on one state field (x += dt * (10 - x) * x / 4: different
step sizes give different results) that writes x to origin[0]; frames are driven through Enhanced_CalculateWeaponMovement
at 1000, 333, 240, 144, 60 and 30 fps from game time 1000, carrying the state (CG_SaveWeaponState's part) and the grid.
- Every step the carried state takes is exactly 5 ms, with the time the game had at that tick.
- After each frame the carried state is exactly the 5 ms simulation up to the last tick at or before the render time,
  the same value at every frame rate; the gun is drawn from one step of the rest to the render time, not saved.
- A jump of over a second restarts the grid at the render time; a 300 ms stall steps 40 times and skips the rest.
- The call hook replaces CG_AddViewWeapon's call at 140078F75.
"""
import math
import struct

from unicorn import x86_const as X

from runtime_link import CALL_HOOK_SIZE, CALL_HOOKS
from test_mouse import dll_static

BUILDS = ["iw5mp_ship"]
PATCH = "P0040"
CG_TIME = 0x1405BD0B0 + 0x6B200
STATE_FIELD = 0x3C
CALLS = []


def f32(x):
    return struct.unpack("<f", struct.pack("<f", x))[0]


def spring(x, dt):
    return f32(x + f32(dt) * (10.0 - x) * x / 4.0)


def fake_movement(mu):
    ws, origin = mu.reg_read(X.UC_X86_REG_RCX), mu.reg_read(X.UC_X86_REG_RDX)
    dt = struct.unpack("<f", bytes(mu.mem_read(ws + 0xC, 4)))[0]
    t = struct.unpack("<i", bytes(mu.mem_read(ws + 0x14, 4)))[0]
    x = struct.unpack("<f", bytes(mu.mem_read(ws + STATE_FIELD, 4)))[0]
    x = spring(x, dt)
    mu.mem_write(ws + STATE_FIELD, struct.pack("<f", x))
    if origin:
        mu.mem_write(origin, struct.pack("<f", x))
    CALLS.append((dt, t, bool(origin)))
    return None


class Viewmodel:
    def __init__(self, ctx):
        self.ctx, self.x, self.grid = ctx, 1.0, bytes(8)

    def frame(self, render_time):
        cg_time = math.floor(render_time)
        offset = render_time - cg_time
        ws = bytearray(0x90)
        struct.pack_into("<f", ws, 0xC, 0.0)
        struct.pack_into("<i", ws, 0x14, cg_time + 7)
        struct.pack_into("<f", ws, STATE_FIELD, self.x)
        grid = dll_static("s_weaponGrid")

        def setup(w):
            w.write(grid, self.grid)
            w.u32(CG_TIME, cg_time)

        def give(mu):
            mu.reg_write(X.UC_X86_REG_XMM0, struct.unpack("<Q", struct.pack("<d", offset))[0])
            return None
        CALLS.clear()
        fakes = self.ctx.hooks({"BG_CalculateWeaponMovement": fake_movement, "CL_RenderTimeOffset": give})
        r = self.ctx.m.call(self.ctx.enhanced("Enhanced_CalculateWeaponMovement"),
                            [ws, bytearray(12), bytearray(12)], "void", setup, fakes, {})
        assert not isinstance(r[0], str), r[0]
        self.grid = bytes(r[2].get(grid + k, self.grid[k:k + 1])[0] for k in range(8))
        self.x = struct.unpack_from("<f", r[1][0], STATE_FIELD)[0]
        drawn = struct.unpack_from("<f", r[1][1], 0)[0]
        last_tick = struct.unpack_from("<i", self.grid, 4)[0]
        return list(CALLS), drawn, last_tick, struct.unpack_from("<i", r[1][0], 0x14)[0]


def simulate(steps):
    x = 1.0
    for _ in range(steps):
        x = spring(x, 0.005)
    return x


def check_same_state_at_every_frame_rate(ctx):
    for fps in (1000, 333, 240, 144, 60, 30):
        vm = Viewmodel(ctx)
        period = 1000.0 / fps
        stepped = 0
        for k in range(int(400 / period)):
            render_time = 1000.0 + k * period
            calls, drawn, last_tick, saved_time = vm.frame(render_time)
            steps, presented = calls[:-1], calls[-1]   # the steps, then the drawn copy
            assert all(c[0] == f32(0.005) for c in steps), (fps, calls)
            want_times = [t + 7 for t in range(last_tick - 5 * (len(steps) - 1), last_tick + 1, 5)] if steps else []
            assert [c[1] for c in steps] == want_times, (fps, steps)
            stepped += len(steps)
            assert last_tick == 5 * math.floor(render_time / 5), (fps, render_time, last_tick)
            assert vm.x == simulate((last_tick - 1000) // 5), (fps, render_time, vm.x)
            assert presented[2] and abs(presented[0] - (render_time - last_tick) / 1000) < 1e-6, (fps, presented)
            assert drawn == spring(vm.x, presented[0]), (fps, drawn)
            assert saved_time == math.floor(render_time) + 7
        assert stepped == (last_tick - 1000) // 5 and stepped > 70, (fps, stepped)


def check_jumps_and_stalls(ctx):
    vm = Viewmodel(ctx)
    vm.frame(1000.0)
    vm.frame(1003.0)
    calls, _, last_tick, _ = vm.frame(1303.0)          # a 300 ms stall: 40 steps, ending on the frame's tick
    assert len(calls) - 1 == 40 and last_tick == 1300, (len(calls), last_tick)
    calls, _, last_tick, _ = vm.frame(9000.4)          # a jump: the grid starts again here, no steps
    assert len(calls) == 1 and last_tick == 9000, (calls, last_tick)
    calls, _, last_tick, _ = vm.frame(500.0)           # back by more than a second: again
    assert len(calls) == 1 and last_tick == 500


def check_hook_in_the_table(ctx):
    h = next(h for h in CALL_HOOKS if h.hook == "Enhanced_CalculateWeaponMovement")
    table = ctx.recon.exports["iw5_call_hooks"]
    target_fn = ctx.original("BG_CalculateWeaponMovement")
    base = target_fn - h.callee
    for i in range(struct.unpack("<Q", bytes(ctx.m.mu.mem_read(table, 8)))[0]):
        rva, target, original = struct.unpack("<QQ5s3x", bytes(ctx.m.mu.mem_read(table + 8 + CALL_HOOK_SIZE * i,
                                                                                   CALL_HOOK_SIZE)))
        if rva == h.site:
            assert target == ctx.enhanced("Enhanced_CalculateWeaponMovement")
            assert struct.unpack("<Bi", original) == (0xE8, target_fn - (base + h.site + 5))
            return
    raise AssertionError("no call hook at CG_AddViewWeapon's weapon movement")


CHECKS = [check_same_state_at_every_frame_rate, check_jumps_and_stalls, check_hook_in_the_table]
