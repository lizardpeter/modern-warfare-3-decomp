"""P0022: com_maxfps up to 1000 and archived; the frame cap waited for to the microsecond, without R_SyncGpu's
Sleep(1) (records/patches.tsv)."""
import struct
import sys
from pathlib import Path

from unicorn import x86_const as X

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "differential"))
import test_common as tc  # noqa: E402
import test_r_init as tr  # noqa: E402
from harness import OBJECTS  # noqa: E402

PATCH = "P0022"
BUILDS = ["iw5mp_ship"]
COM_MAXFPS = 0x144AC5868
TIMESCALE = 0x140561330
DVAR = OBJECTS + 0xE00
FREQ = 10_000_000  # performance counter ticks per second in the model


def check_com_maxfps_goes_to_1000(ctx):
    """The same registrations in the same order, except com_maxfps: 0 to 1000, archived, default 333."""
    from test_online import installed_redirect
    entry = ctx.original("Com_InitDvars")
    case = tc.CASES[0]
    names = {a: n for n in list(case["observe"]) for a in ctx.hooks({n: 0})}

    def run():
        _, _, writes, observed = ctx.m.call(entry, [], "void", setup=case["inputs"][2]["setup"],
                                            fakes=ctx.hooks(case["fakes"]), observe=ctx.hooks(case["observe"]))
        return writes, [(names[c[0]], *c[1:]) for c in observed]
    want_writes, want = run()
    with installed_redirect(ctx, entry):
        got_writes, got = run()
    name = [c for c in got if c[1:2] == (b"name",)]  # P0053's
    assert len(name) == 1, name
    got.remove(name[0])
    assert want[0] == ("Dvar_RegisterInt", b"com_maxfps", 85, 0, 100, 0, b"Cap frames per second"), want[0]
    assert got[0] == ("Dvar_RegisterInt", b"com_maxfps", 333, 0, 1000, 1, b"Cap frames per second"), got[0]
    assert got[1:] == want[1:], "another registration changed"
    globals_ = lambda w: {a: v for a, v in w.items() if 0x144AC5000 <= a < 0x144AC6000}  # noqa: E731
    assert globals_(got_writes) == globals_(want_writes), "a dvar went to another global"


class Clock:
    """The performance counter, the millisecond clock and the waits on one virtual time (in counter ticks). Each
    counter read moves it on a microsecond (a spin); timer waits move it to their due time; Sleep(1) a millisecond."""

    def __init__(self):
        self.t = 5 * FREQ
        self.due = None
        self.sleeps = 0
        self.timer_waits = 0
        self.state = {}  # the DLL's statics between frames

    def ms(self):
        return self.t * 1000 // FREQ

    def imports(self):
        def qpc(m, mu):
            self.t += FREQ // 1_000_000
            mu.mem_write(mu.reg_read(X.UC_X86_REG_RCX), struct.pack("<q", self.t))
            mu.reg_write(X.UC_X86_REG_RAX, 1)

        def freq(m, mu):
            mu.mem_write(mu.reg_read(X.UC_X86_REG_RCX), struct.pack("<q", FREQ))
            mu.reg_write(X.UC_X86_REG_RAX, 1)

        def create_timer(m, mu):
            assert mu.reg_read(X.UC_X86_REG_R8) & 2, "not a high-resolution timer"
            mu.reg_write(X.UC_X86_REG_RAX, 0x7A11)

        def set_timer(m, mu):
            due = struct.unpack("<q", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RDX), 8)))[0]
            assert due < 0, "the frame timer is set relative"
            self.due = self.t + (-due) * FREQ // 10_000_000
            mu.reg_write(X.UC_X86_REG_RAX, 1)

        def wait(m, mu):
            assert mu.reg_read(X.UC_X86_REG_RCX) == 0x7A11 and self.due is not None, "waited on something else"
            self.t, self.due = max(self.t, self.due), None
            self.timer_waits += 1
            mu.reg_write(X.UC_X86_REG_RAX, 0)

        def sleep(m, mu):
            self.sleeps += 1
            self.t += FREQ // 1000

        return {"kernel32.dll!QueryPerformanceCounter": (qpc, 0),
                "kernel32.dll!QueryPerformanceFrequency": (freq, 0),
                "kernel32.dll!CreateWaitableTimerExW": (create_timer, 0),
                "kernel32.dll!SetWaitableTimer": (set_timer, 0),
                "kernel32.dll!WaitForSingleObject": (wait, 0),
                "kernel32.dll!Sleep": (sleep, 0)}


STATICS = ("s_qpcFrequency", "s_frameStart", "s_frameTimer", "s_deadline")


def frame(ctx, entry, clock, max_fps, work=0.0):
    """One R_SyncGpu with the GPU caught up; `work` seconds of the frame pass before it. Returns when it ended. The
    harness undoes every write after a call, so the DLL's statics are carried from one frame to the next here."""
    from test_mouse import dll_static
    statics = [dll_static(n) for n in STATICS]
    clock.t += int(work * FREQ)

    def setup(w):
        for a in statics:
            w.write(a, clock.state.get(a, bytes(8)))
        w.write(DVAR, bytes(0x10) + struct.pack("<i", max_fps) + bytes(12))
        w.write(COM_MAXFPS, struct.pack("<Q", DVAR))
        w.write(TIMESCALE, struct.pack("<f", 1.0))
        w.write(tr.G["g_frontEndSwapFrame"], struct.pack("<i", 7))
        w.write(tr.G["g_gpuSwapFrame"], struct.pack("<i", 7))
        # Com_Frame's whole-millisecond wait: 1 ms when uncapped (a frame at least moves the game's clock)
        w.write(tr.G["g_maxFpsWaitTime"], struct.pack("<i", 0 if max_fps else 1))
        w.write(tr.G["g_sceneUpdateSound"], struct.pack("<i", 0))
        w.write(tr.G["msecPerRawTimerTick"], struct.pack("<d", 0.0003))
    fakes = ctx.hooks({"R_CheckLostDevice": lambda mu: 1, "Sys_Milliseconds": lambda mu: clock.ms() & 0xFFFFFFFF,
                       "sub_1401E04D0": lambda mu: 0, "Sys_IsRendererReady2": lambda mu: 1,
                       "CL_UpdateSound": lambda mu: 0, "R_ProcessWorkerCmdsWithTimeout": lambda mu: 0,
                       "mjpeg_is_encoding": lambda mu: 0})
    result = ctx.m.call(entry, [0], "void", setup=setup, fakes=fakes, limit=5_000_000)
    assert not isinstance(result[0], str), result[0]
    for a in statics:
        clock.state[a] = b"".join(result[2].get(a + i, clock.state.get(a, bytes(8))[i:i + 1]) for i in range(8))
    return clock.t


def check_frames_start_on_the_cadence(ctx):
    """144 is 144: frames start 1/144 s apart to the microsecond; uncapped runs at most at 1000 fps on the game's
    millisecond clock; a frame more than a period late starts the cadence again; no Sleep(1)."""
    from test_online import installed_redirect
    entry = ctx.original("R_SyncGpu")
    clock = Clock()
    ctx.imports(clock.imports())
    with installed_redirect(ctx, entry):
        for fps in (144, 240, 60, 1000):
            frame(ctx, entry, clock, fps)            # starts the cadence
            starts = [frame(ctx, entry, clock, fps, work=0.3 / fps) for _ in range(12)]
            gaps = [b - a for a, b in zip(starts, starts[1:])]
            period = FREQ / fps
            assert all(abs(g - period) <= 20 for g in gaps), (fps, gaps)  # within 2 microseconds
            # a frame that takes two periods: no catching up afterwards, the next one a full period later
            late = frame(ctx, entry, clock, fps, work=2.5 / fps)
            after = frame(ctx, entry, clock, fps, work=0.0001)
            assert abs((after - late) - period) <= 20, (fps, after - late, period)
        frame(ctx, entry, clock, 0)
        starts = [frame(ctx, entry, clock, 0) for _ in range(10)]
        ms = [s * 1000 // FREQ for s in starts]
        assert all(b - a >= 1 for a, b in zip(ms, ms[1:])), ms  # at least a millisecond on the game's clock
        assert all(b - a <= FREQ * 13 // 10000 for a, b in zip(starts, starts[1:])), "uncapped waited"
    assert clock.sleeps == 0, f"{clock.sleeps} Sleep calls"
    assert clock.timer_waits > 0, "never slept on the timer"


def check_everything_else_is_the_original(ctx):
    """With com_maxfps 0 the calls R_SyncGpu makes, and the globals it leaves, are the original's on every input of
    the faithful test, but for the Sleep(1) and the last wait's test (R_FinishCoarseWait for R_FinishWaitRenderer)."""
    from test_online import installed_redirect
    entry = ctx.original("R_SyncGpu")
    case = tr.CASES[0]
    finish_wait = ctx.original("R_FinishWaitRenderer")
    clock = Clock()
    imports = clock.imports()
    names = {a: n for n in case["observe"] for a in ctx.hooks({n: 0})}
    for i, inp in enumerate(tr.inputs()):
        def setup(w, inp=inp):
            inp["setup"](w)
            w.write(DVAR, bytes(0x20))
            w.write(COM_MAXFPS, struct.pack("<Q", DVAR))
            w.write(TIMESCALE, struct.pack("<f", 1.0))
        fakes = dict(case["fakes"], mjpeg_is_encoding=lambda mu: 0)
        runs = []
        for enhanced in (False, True):
            ctx.imports(imports)
            clock.sleeps = 0
            if enhanced:
                with installed_redirect(ctx, entry):
                    r = ctx.m.call(entry, inp["args"], "void", setup=setup, fakes=ctx.hooks(fakes),
                                   observe=ctx.hooks(case["observe"]), limit=5_000_000)
            else:
                r = ctx.m.call(entry, inp["args"], "void", setup=setup, fakes=ctx.hooks(fakes),
                               observe=ctx.hooks(case["observe"]))
            assert not isinstance(r[0], str), (i, enhanced, r[0])
            # a function's address the DLL passes is its thunk into the exe: compared as the exe's
            calls = [(names[c[0]], *(ctx.canon.code(x) if isinstance(x, int) else x for x in c[1:])) for c in r[3]]
            # the enhanced wait reads the clock as often as it needs to: compare the rest
            calls = [c for c in calls if c[0] != "Sys_Milliseconds"]
            runs.append((calls, {a: v for a, v in r[2].items() if 0x144400000 <= a < 0x148000000}, clock.sleeps))
        (want, want_w, want_sleeps), (got, got_w, got_sleeps) = runs
        if want and want[-1][0] == "R_ProcessWorkerCmdsWithTimeout":
            assert want[-1][1] == finish_wait, want[-1]
            assert got[-1][0] == "R_ProcessWorkerCmdsWithTimeout" and got[-1][1] != finish_wait, got[-1]
            want, got = want[:-1], got[:-1]
        assert got == want, (i, got, want)
        assert got_w == want_w, (i, got_w, want_w)
        assert want_sleeps == 1 and got_sleeps == 0, (i, want_sleeps, got_sleeps)


CHECKS = [check_com_maxfps_goes_to_1000, check_frames_start_on_the_cadence, check_everything_else_is_the_original]
