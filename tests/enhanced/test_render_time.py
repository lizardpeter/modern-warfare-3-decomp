"""P0032 (B0027): the microsecond clock and the fractional render time.

- The clock: Sys_Milliseconds is the floor of the performance counter's microseconds since the first read, for
  several frequencies; the first call still sets the original's bases and flag; before it, the key timing's read
  reports nothing (and doesn't start the clock).
- CL_RunOncePerClientFrame writes exactly the original's globals on the differential test's 72 inputs, and keeps
  cls.realtime in microseconds: 1000 * cls.realtime + the clamped time past com_frameTime.
- T_r over runs of frames at 2.5, 4.17, 6.94 and 16.67 ms: each frame it moves by the frame's real length (within
  2 us), monotonic, in [cl.serverTime, +1) when nothing is corrected. A +1, -1, -2 or +2 correction of cl.serverTime
  doesn't move it, and it is back on cl.serverTime + fraction within one snapshot interval; a 300 ms reset jumps.
- Other entities: with no offset CG_SetFrameInterpolation is the original's bit for bit on its 94 inputs; with an
  offset the blend is (since + offset) / span.
"""
import struct

from unicorn import x86_const as X

import test_cg_ents_mp as TE
import test_cl_main_mp as TC
from test_mouse import dll_static

BUILDS = ["iw5mp_ship"]
PATCH = "P0032"
CLS = 0x141128D10
CL = 0x140E1ED70
COM_FRAMETIME = 0x144AC55E4
FLAG, BASE, COUNTER = 0x148A8CD5C, 0x148A8CD60, 0x148A8CD68
CLOCK = {"qpc": 0, "freq": 10_000_000, "tgt": 5000}
CARRY = [("s_clockState", 8), ("s_clockFrequency", 8), ("s_clockBase", 8), ("s_realtimeUs", 8), ("s_frame", 8),
         ("s_rt", 96)]


def imports(ctx):
    def qpc(m, mu):
        mu.mem_write(mu.reg_read(X.UC_X86_REG_RCX), struct.pack("<q", CLOCK["qpc"]))
        mu.reg_write(X.UC_X86_REG_RAX, 1)

    def freq(m, mu):
        mu.mem_write(mu.reg_read(X.UC_X86_REG_RCX), struct.pack("<q", CLOCK["freq"]))
        mu.reg_write(X.UC_X86_REG_RAX, 1)

    def tgt(m, mu):
        mu.reg_write(X.UC_X86_REG_RAX, CLOCK["tgt"])
    ctx.imports({"kernel32.dll!QueryPerformanceCounter": (qpc, 0),
                 "kernel32.dll!QueryPerformanceFrequency": (freq, 0), "winmm.dll!timeGetTime": (tgt, 0)})


class State:
    """The DLL's statics, carried from one call to the next (the harness undoes every write)."""

    def __init__(self):
        self.mem = {}

    def setup(self, w):
        for name, n in CARRY:
            w.write(dll_static(name), self.mem.get(name, bytes(n)))

    def keep(self, writes):
        for name, n in CARRY:
            a = dll_static(name)
            old = self.mem.get(name, bytes(n))
            self.mem[name] = bytes(writes.get(a + i, old[i:i + 1])[0] for i in range(n))


def call(ctx, fn, args, ret, state, extra=None, fakes=None):
    def setup(w):
        state.setup(w)
        if extra:
            extra(w)
    r = ctx.m.call(fn, args, ret, setup, ctx.hooks(fakes or {}), {})
    assert not isinstance(r[0], str), r[0]
    state.keep(r[2])
    return r


def check_clock(ctx):
    imports(ctx)
    for freq in (10_000_000, 3_579_545, 2_533_333, 1_000_000_000):
        state = State()
        CLOCK.update(freq=freq, qpc=123456789, tgt=777)
        r = call(ctx, ctx.enhanced("Sys_Milliseconds"), [], "uint", state, lambda w: w.u32(FLAG, 0))
        assert r[0] == 0, r[0]
        assert struct.unpack("<i", bytes(r[2][BASE + i][0] for i in range(4)))[0] == 777
        assert r[2][FLAG][0] == 1 and (COUNTER in r[2])
        for ticks in (1, freq // 1000 - 1, freq // 1000, freq // 3, 7 * freq + 5, 3_600 * freq + freq // 7):
            CLOCK["qpc"] = 123456789 + ticks
            got = call(ctx, ctx.enhanced("Sys_Milliseconds"), [], "uint", state, lambda w: w.u32(FLAG, 1))[0]
            assert got == ticks * 1000 // freq, (freq, ticks, got)


def check_key_clock_waits_for_the_game(ctx):
    imports(ctx)
    state = State()
    r = call(ctx, ctx.enhanced("Sys_MillisecondsIfStarted"), [b"\0" * 4], "int", state, lambda w: w.u32(FLAG, 0))
    assert r[0] & 0xFF == 0 and not state.mem.get("s_clockState", bytes(8)).strip(b"\0"), "the clock started early"


def check_client_frame(ctx):
    imports(ctx)
    fakes = {"Live_Frame": lambda mu: 0, "R_SyncGpu": lambda mu: 0, "IN_Frame": lambda mu: 0}
    for i, inp in enumerate(TC.inputs()):
        want = ctx.m.call(ctx.original("CL_RunOncePerClientFrame"), inp["args"], "void", inp["setup"],
                          ctx.hooks(fakes), {})
        state = State()
        CLOCK.update(freq=10_000_000, qpc=0)
        call(ctx, ctx.enhanced("Sys_Microseconds"), [], "int64", state)  # the clock's base: qpc 0

        start = {}

        class Recording:
            def __init__(self, w):
                self.w = w

            def u32(self, va, v):
                start[va] = v
                self.w.u32(va, v)

            def __getattr__(self, name):
                return getattr(self.w, name)

        def extra(w, f=inp["setup"]):
            f(Recording(w))
        got = call(ctx, ctx.enhanced("CL_RunOncePerClientFrame"), inp["args"], "void", state, extra, fakes)
        game = {a: v for a, v in got[2].items() if a < 0x180000000}
        assert game == want[2], f"input {i}: different writes"
        realtime = struct.unpack("<i", bytes(want[2].get(CLS + 0x120 + k, struct.pack("<I", start[CLS + 0x120] & 0xFFFFFFFF)[k:k + 1])[0]
                                             for k in range(4)))[0]
        us = struct.unpack("<q", state.mem["s_realtimeUs"])[0]
        assert 0 <= us - 1000 * realtime <= 999, (i, us, realtime)


class Client:
    """Drives the enhanced CL_RunOncePerClientFrame then CL_RenderTime, frame by frame, as Com_Frame would."""

    def __init__(self, ctx):
        imports(ctx)
        self.ctx, self.state = ctx, State()
        CLOCK.update(freq=10_000_000, qpc=0)
        call(ctx, ctx.enhanced("Sys_Microseconds"), [], "int64", self.state)
        self.fakes = {"Live_Frame": lambda mu: 0, "R_SyncGpu": lambda mu: 0, "IN_Frame": lambda mu: 0}
        self.realtime, self.last_com = 0, 0

    def frame(self, now_us, com, msec, server):
        """now_us: the counter's time; com: com_frameTime; msec: Com_Frame's msec; server: cl.serverTime after."""
        CLOCK["qpc"] = now_us * 10

        def extra(w, com=com, last=self.last_com, rt=self.realtime):
            w.u32(COM_FRAMETIME, com)
            w.u32(0x140E1EB74, last)
            w.u32(CLS + 0x120, rt)
            w.u8(CLS + 0x124, 0)
            w.u8(CLS + 0x125, 0)
            w.u32(0x1411D0B48, 1)
        call(self.ctx, self.ctx.enhanced("CL_RunOncePerClientFrame"), [msec, ("f", 1.0)], "void", self.state, extra,
             self.fakes)
        self.realtime += msec
        self.last_com = com

        def cl(w, server=server, rt=self.realtime):
            w.u32(CLS + 0x120, rt)
            w.write(CL + 0x3358, struct.pack("<i", server))
            w.write(CL + 0x331C, struct.pack("<i", server - server % 50))
        return call(self.ctx, self.ctx.enhanced("CL_RenderTime"), [], "double", self.state, cl)[0]

    def realtime_us(self):
        return struct.unpack("<q", self.state.mem["s_realtimeUs"])[0]


def frames(ctx, period_ms, n, corrections=None):
    """n frames of period_ms real time: Com_Frame's integer msec as the game counts it, cl.serverTime following
    cls.realtime (+ the corrections at given frames). Returns [(serverTime, T_r, fraction)]."""
    corrections = corrections or {}
    c = Client(ctx)
    delta, out = 100000, []
    for k in range(1, n + 1):
        now_us = int(round(k * period_ms * 1000))
        com = now_us // 1000           # the game's ms clock this frame (com_frameTime)
        delta += corrections.get(k, 0)
        tr = c.frame(now_us, com, com - c.last_com, c.realtime + com - c.last_com + delta)
        out.append((c.realtime + delta, tr, (now_us - 1000 * com) / 1000))
    return out


def check_time_past_the_frame_is_clamped(ctx):
    for lag_us, want in ((250, 250), (999, 999), (1000, 999), (4321, 999), (-1, 0), (-700, 0)):
        c = Client(ctx)
        c.frame(10_000_000 + lag_us, 10_000, 10_000, 10_000)
        assert c.realtime_us() - 1000 * c.realtime == want, (lag_us, c.realtime_us() - 1000 * c.realtime)


def check_render_time_never_steps_back(ctx):
    c = Client(ctx)
    t0 = c.frame(1_000_900, 1000, 1000, 5000)   # 0.9 ms past the frame
    t1 = c.frame(1_001_100, 1001, 0, 5000)      # no msec counted, and the read lands 0.1 ms past the frame
    assert t0 == 5000.9 and t1 == t0, (t0, t1)
    t2 = c.frame(1_002_500, 1002, 2, 5002)
    assert abs(t2 - 5002.5) < 1e-9, t2
    t3 = c.frame(1_003_500, 1003, 1, 4700)      # a 300 ms reset back: jumps
    assert abs(t3 - 4700.5) < 1e-9, t3


def check_render_time_is_smooth(ctx):
    for period in (2.5, 1000 / 240, 1000 / 144, 1000 / 60):
        run = frames(ctx, period, 60)
        for (s0, t0, _), (s1, t1, f1) in zip(run, run[1:]):
            assert abs((t1 - t0) - period) < 0.002, (period, t1 - t0)
            assert abs(t1 - (s1 + f1)) < 1e-6, (period, s1, f1, t1)


def check_corrections_are_slewed(ctx):
    period = 1000 / 144
    for corr in (1, -1, -2, 2):
        run = frames(ctx, period, 40, {10: corr})
        steps = [t1 - t0 for (_, t0, _), (_, t1, _) in zip(run, run[1:])]
        assert all(s >= 0 for s in steps), (corr, steps)
        assert abs(steps[8] - period) < 0.002, (corr, steps[8])  # frame 9 -> 10: the correction lands unseen
        for j in range(0, 30):
            server, tr, f = run[9 + j]
            # the slew runs back to 0 linearly over one snapshot interval (50 ms)
            want = -corr * max(0.0, 1 - j * period / 50)
            assert abs((tr - server - f) - want) < 0.002, (corr, j, tr - server - f, want)
    run = frames(ctx, period, 20, {10: 300})
    assert run[9][1] - run[8][1] > 290, "a reset doesn't jump"


def check_entities_blend_at_the_render_time(ctx):
    for i, inp in enumerate(TE.inputs()):
        fakes = ctx.hooks({"CL_Demo_GetJumpTimeFlag": TE.jump, "CL_RenderTimeOffset": lambda mu: 0})
        want = ctx.m.call(ctx.original("CG_SetFrameInterpolation"), inp["args"], "void", inp["setup"],
                          ctx.hooks({"CL_Demo_GetJumpTimeFlag": TE.jump}), {})
        got = ctx.m.call(ctx.enhanced("CG_SetFrameInterpolation"), inp["args"], "void", inp["setup"], fakes, {})
        assert got[2] == want[2], f"input {i}: not the original with no offset"
    for offset in (0.25, 0.6, 0.999, -0.5):
        def setup(w, f=TE.case(1000, 1050, 1010)["setup"]):
            f(w)

        def give(mu, offset=offset):
            mu.reg_write(X.UC_X86_REG_XMM0, struct.unpack("<Q", struct.pack("<d", offset))[0])
            return None
        fakes = ctx.hooks({"CL_Demo_GetJumpTimeFlag": lambda mu: 0, "CL_RenderTimeOffset": give})
        got = ctx.m.call(ctx.enhanced("CG_SetFrameInterpolation"), [0], "void", setup, fakes, {})
        fi = struct.unpack("<f", bytes(got[2][0x1406282A8 + k][0] for k in range(4)))[0]
        want = struct.unpack("<f", struct.pack("<f", (10 + offset) / 50))[0]
        assert fi == want, (offset, fi, want)


CHECKS = [check_clock, check_key_clock_waits_for_the_game, check_client_frame, check_time_past_the_frame_is_clamped,
          check_render_time_never_steps_back, check_render_time_is_smooth,
          check_corrections_are_slewed, check_entities_blend_at_the_render_time]
