"""P0033 (B0026, B0028): user commands at fixed 5 ms ticks of cl.serverTime.

Frames are driven through the enhanced CL_CreateNewCommands with CreateCmd faked (a command stamped with cl.serverTime,
with the frame's angles and buttons); the ring, cmdNumber and the tick state are carried from frame to frame.
- At 1000, 333, 240, 144, 60 and 30 fps: the stored commands are every multiple of 5 ms in order, with nothing missed
  or repeated, and after each frame the newest is the last tick at or before cl.serverTime.
- Angles: a tick between two frames gets the angles interpolated between them the short way round (across the 16-bit
  wrap too); a tick on the frame gets the frame's.
- Buttons: a press in a frame without a tick is in the next command, and only until a command carries it.
- A small correction of cl.serverTime back never repeats or goes back in command time; a new map (time back by 30 s)
  starts again; a stall of 300 ms makes 24 commands ending on the frame's tick.
- While migrating, the original's default command, one a frame; before CA_PRIMED or while capturing a screenshot,
  nothing.
- The ring then holds 635 ms (B0026) at every frame rate.
"""
import struct

from unicorn import x86_const as X

from test_mouse import dll_static

BUILDS = ["iw5mp_ship"]
PATCH = "P0033"
CL = 0x140E1ED70
CMDS, CMD_NUMBER, SERVER_TIME = CL + 0x3500, CL + 0x4B00, CL + 0x3358
CLIENT_UI = 0x140E1EB90
CONNECTION, MIGRATION = CLIENT_UI + 0x5C, CLIENT_UI + 0x4
SCREENSHOT = 0x1405C040C
TICKS_SIZE = 28
FRAME = {}


def create_cmd(mu):
    out = mu.reg_read(X.UC_X86_REG_RCX)
    cmd = struct.pack("<ii3iii", FRAME["now"], FRAME["buttons"], *FRAME["angles"], 7, 0) + bytes([0x7F, 0x81]) + \
        bytes(range(10, 24))
    assert len(cmd) == 0x2C
    mu.mem_write(out, cmd)
    FRAME["made"] = FRAME.get("made", 0) + 1
    return out


class Client:
    def __init__(self, ctx, number=1000):
        self.ctx = ctx
        self.ring = bytearray(0x1600)
        self.number = number
        self.ticks = bytes(TICKS_SIZE)
        self.default = []

    def frame(self, now, angles=(0, 0, 0), buttons=0, state=9, migration=0, screenshot=0):
        FRAME.update(now=now, angles=angles, buttons=buttons, made=0)
        ticks = dll_static("s_ticks")

        def setup(w):
            w.write(CMDS, bytes(self.ring))
            w.u32(CMD_NUMBER, self.number & 0xFFFFFFFF)
            w.write(ticks, self.ticks)
            w.u32(CONNECTION, state)
            w.u32(MIGRATION, migration)
            w.u32(SCREENSHOT, screenshot)
            w.write(SERVER_TIME, struct.pack("<i", now))

        def default(mu):
            self.default.append((mu.reg_read(X.UC_X86_REG_RCX), mu.reg_read(X.UC_X86_REG_RDX)))
            return None
        fakes = self.ctx.hooks({"CreateCmd": create_cmd, "MSG_SetDefaultUserCmd": default})
        r = self.ctx.m.call(self.ctx.enhanced("CL_CreateNewCommands"), [0], "void", setup, fakes, {})
        assert not isinstance(r[0], str), r[0]
        writes = r[2]
        before = self.number
        for a, v in writes.items():
            if CMDS <= a < CMDS + 0x1600:
                self.ring[a - CMDS] = v[0]
        self.number = struct.unpack("<i", bytes(writes.get(CMD_NUMBER + k, struct.pack("<i", self.number)[k:k + 1])[0]
                                                for k in range(4)))[0]
        self.ticks = bytes(writes.get(ticks + k, self.ticks[k:k + 1])[0] for k in range(TICKS_SIZE))
        return [self.cmd(n) for n in range(before + 1, self.number + 1)]

    def cmd(self, n):
        raw = bytes(self.ring[(n & 0x7F) * 0x2C:(n & 0x7F) * 0x2C + 0x2C])
        t, b, a0, a1, a2 = struct.unpack("<ii3i", raw[:20])
        return {"time": t, "buttons": b, "angles": (a0, a1, a2), "raw": raw}


def run(ctx, period_ms, seconds=0.8, start=40001):
    c = Client(ctx)
    out, realtime_us = [], 0
    for k in range(int(seconds * 1000 / period_ms)):
        realtime_us += period_ms * 1000
        now = start + int(realtime_us // 1000)
        out.append((now, c.frame(now)))
    return out


def check_every_tick_once(ctx):
    for fps in (1000, 333, 240, 144, 60, 30):
        frames = run(ctx, 1000 / fps)
        times = [cmd["time"] for _, cmds in frames for cmd in cmds]
        assert times == list(range(times[0], times[-1] + 1, 5)), (fps, times[:12])
        assert all(t % 5 == 0 for t in times), fps
        newest = None
        for now, cmds in frames:
            if cmds:
                newest = cmds[-1]["time"]
            assert newest is not None and newest <= now < newest + 5, (fps, now, newest)
            if fps > 200:
                assert len(cmds) <= 1, (fps, now, len(cmds))
        # B0026: the 128-command ring covers 635 ms at any frame rate
        assert (times[-1] - times[-128]) == 635, fps


def check_angles_between_frames(ctx):
    c = Client(ctx)
    c.frame(1003, angles=(100, 0, 0))
    cmds = c.frame(1013, angles=(1100, 65000, 7))   # ticks 1005, 1010 between, 1015 not yet
    assert [x["time"] for x in cmds] == [1005, 1010], cmds
    assert cmds[0]["angles"] == (100 + 200, (0 - 536 * 2 // 10) & 0xFFFF, 1), cmds[0]["angles"]
    assert cmds[1]["angles"][0] == 100 + 700, cmds[1]["angles"]
    on = c.frame(1015, angles=(2000, 300, 7))       # the tick on the frame takes the frame's angles
    assert [x["time"] for x in on] == [1015] and on[0]["angles"] == (2000, 300, 7), on
    # across the wrap: 65500 -> 100 is +136, not -65400
    c = Client(ctx)
    c.frame(2000, angles=(65500, 0, 0))
    cmds = c.frame(2010, angles=(100, 0, 0))
    assert [x["angles"][0] for x in cmds] == [(65500 + 68) & 0xFFFF, 100], cmds
    # rounded to the nearest: 2/3 of a count is 1, either way round
    c = Client(ctx)
    c.frame(1004, angles=(10, 10, 0))
    cmds = c.frame(1007, angles=(12, 8, 0))
    assert [x["angles"][:2] for x in cmds] == [(11, 9)], cmds


def check_presses_between_ticks(ctx):
    c = Client(ctx)
    c.frame(3000, buttons=0)
    assert c.frame(3001, buttons=0x1) == []          # a press in a frame with no tick
    assert c.frame(3003, buttons=0x0) == []
    cmds = c.frame(3005, buttons=0x200)
    assert [x["buttons"] for x in cmds] == [0x201], cmds
    cmds = c.frame(3010, buttons=0x0)
    assert [x["buttons"] for x in cmds] == [0x0], cmds
    many = c.frame(3027, buttons=0x40)               # every tick of a long frame holds the frame's buttons
    assert [x["buttons"] for x in many] == [0x40] * 3, many


def check_time_never_goes_back(ctx):
    c = Client(ctx)
    seen = []
    for now in (5000, 5003, 5006, 5004, 5005, 5009, 5010, 5008, 5016):
        seen += [x["time"] for x in c.frame(now)]
    assert seen == [5000, 5005, 5010, 5015], seen
    # a new map: 30 s back starts again; a 300 ms stall makes 24 commands ending on the frame's tick
    c = Client(ctx)
    c.frame(40000)
    again = c.frame(10002)
    assert [x["time"] for x in again] == [10000], again
    stall = c.frame(10303)
    times = [x["time"] for x in stall]
    assert len(times) == 24 and times[-1] == 10300 and times == list(range(10185, 10301, 5)), times


def check_migration_and_states(ctx):
    c = Client(ctx)
    c.frame(6000)
    n = c.number
    cmds = c.frame(6013, migration=1)
    assert FRAME["made"] == 0 and c.number == n + 1 and len(c.default) == 1, (c.number, c.default)
    assert c.default[0] == (CL + 8, CMDS + ((n + 1) & 0x7F) * 0x2C), c.default
    after = c.frame(6020)                              # migration over: the ticks start again from now
    assert [x["time"] for x in after] == [6020], after
    for kw in ({"state": 7}, {"state": 0}, {"screenshot": 1}):
        c = Client(ctx)
        assert c.frame(7000, **kw) == [] and FRAME["made"] == 0 and c.number == 1000, kw
    c = Client(ctx)
    assert [x["time"] for x in c.frame(7001, state=8)] == [7000]  # CA_PRIMED makes commands, as the original


def check_rest_of_the_command_is_the_frame(ctx):
    c = Client(ctx)
    c.frame(8000)
    for cmd in c.frame(8012, angles=(5, 6, 7)):
        assert cmd["raw"][20:] == struct.pack("<ii", 7, 0) + bytes([0x7F, 0x81]) + bytes(range(10, 24)), cmd["raw"]


CHECKS = [check_every_tick_once, check_angles_between_frames, check_presses_between_ticks, check_time_never_goes_back,
          check_migration_and_states, check_rest_of_the_command_is_the_frame]
