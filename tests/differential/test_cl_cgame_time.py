"""Compare both Store time adjustment algorithms, first snapshots and demo clock transitions."""
from itertools import product
import random
import struct

CL, UI, CLS = 0x140E1ED70, 0x140E1EB90, 0x141128D10
PLAYBACK, STATS = 0x142000000, 0x1448DB2AC
rng = random.Random(0xC56A0)


def setup(*, real=10000, snap=10100, delta=50, previous=10050, clock=10020, floor=9950, extrapolated=False,
          new=True, state=9, valid=1, flags=0, old_frame=0, host=b"other", pause=(0, 0, 0), demo=None,
          method=0, scale=1.0, count=4, error=0, bookend=False, average=0, fraction=0, frame=16):
    # Use distinct divisor pairs so the bookend and penalty branches have different speed limits.
    dvars = {0x1411D0A68: 2, 0x1411D0A70: 3, 0x1411D0A78: 4, 0x1411D0A80: 5, 0x1411D0A88: 10,
             0x1411D0A90: 15, 0x1411D0AB0: -20, 0x1411D0AD8: count, 0x1411D0AF0: method,
             0x144AC5638: pause[0], 0x144AC5630: pause[1], 0x144AC55F8: pause[2]}
    errors = [error + rng.randint(1, 500) if i < count else error - 200 for i in range(10)]
    errors[rng.randrange(count)] = error

    def run(w):
        for address, value in dvars.items():
            w.ptr(address, w.alloc(struct.pack("<16xi", value)))
        w.write(CLS + 8, host + b"\0")
        w.write(CLS + 0x118, struct.pack("<ifi", frame, frame / 1000.0, real))
        w.u32(UI + 0x5C, state)
        w.write(CL + 0x3314, struct.pack("<5i", valid, flags, snap, 93, -1))
        w.write(CL + 0x3348, struct.pack("<3i", previous, floor, extrapolated))
        w.write(CL + 0x3358, struct.pack("<4i", clock, old_frame, delta, new))
        w.write(CL + 0x3374, struct.pack("<4i", fraction, average, 45, bookend))
        w.write(CL + 0x3384, struct.pack("<10i", *errors))
        w.write(STATS, struct.pack("<7i", 12, 33, 3, 14, -66, 4, -31))
        w.f32(0x140561330, scale)
        w.u32(0x1411038F0, 2 if demo else 0)
        w.ptr(0x1408294B8, PLAYBACK if demo else 0)
        if demo:
            paused, completed, recording, clip, preview, jump, multiple = demo
            w.ptr(0x14080E2A8, w.alloc(bytes(16) + bytes([paused])))
            w.u8(PLAYBACK + 8, completed)
            w.u8(PLAYBACK + 12, jump)
            w.u32(PLAYBACK + 0x31E270, 3 if preview else recording)
            w.u8(PLAYBACK + 0x51E979, multiple)
            w.u8(PLAYBACK + 0x51E9B8, clip or preview)
            w.u8(0x141103900, clip)
    return {"args": [0], "setup": run}


def adjust_inputs():
    for count, error, (bookend, average) in product(
            [1, 4, 10], [-600, -119, -25, -1, 0, 1, 12, 75, 400], [(True, 0), (False, -21), (False, -20)]):
        for frame in [1, 16, 50]:
            yield setup(count=count, frame=frame, error=error, bookend=bookend, average=average,
                        clock=10050 - rng.choice([0, 1, 3, 18, 200]), fraction=rng.choice([-499, -1, 0, 499]))
    yield setup(demo=(0,) * 7, error=200)


def game_inputs():
    # Primed, active, inactive and invalid snapshots. Exercise the embedded first-snapshot reset.
    for state, flags, new in product([-1, 0, 4, 5, 7, 8, 9, 10], [0, 2], [False, True]):
        yield setup(state=state, flags=flags, new=new)
    for pause in product([0, 1], repeat=3):
        yield setup(pause=pause, valid=0, error=34)
    for host in (b"LoCalHost", b"other"):
        yield setup(host=host, old_frame=10101, error=-60)

    # Crossing either side of the 100/500 ms correction thresholds, with the extra elapsed-time
    # subtraction on positive errors only. Check monotonicity and the eight ms extrapolation test.
    for shift, elapsed in product([-501, -500, -101, -100, -1, 0, 1, 100, 101, 500, 501], [-1, 0, 35, 500, 501]):
        previous = 10000 + 16 + 50 + shift
        for scale in (1.0, 0.5):
            yield setup(method=1, previous=previous, snap=previous + elapsed, scale=scale,
                        floor=rng.choice([9980, 10065]), extrapolated=rng.randrange(2))
    for snap, new in product([10056, 10057, 10058, 10059, 10060], [False, True]):
        yield setup(method=1, snap=snap, new=new, floor=10066)

    # Playback, recording while paused, clip preview, jumps, repeated reads and completion.
    for state, method, demo in product([5, 8, 9], [0, 1], [
            (0, 0, 0, 0, 0, 0, 0), (0, 0, 0, 0, 0, 0, 1), (1, 0, 1, 0, 0, 0, 0),
            (0, 1, 0, 0, 0, 0, 0), (0, 0, 0, 1, 0, 1, 0), (0, 0, 0, 0, 1, 0, 0)]):
        yield setup(state=state, method=method, demo=demo)


def advance_demo(mu):
    # A reader can advance the connection into the primed state. Stop any end-of-frame read loop.
    if int.from_bytes(mu.mem_read(UI + 0x5C, 4), "little") < 8:
        mu.mem_write(UI + 0x5C, struct.pack("<I", 8))
    return 0


def ignore(mu):
    pass


CASES = [
    dict(name="CL_AdjustTimeDelta", ret="void", builds=["iw5mp_ship"], inputs=list(adjust_inputs()),
         fakes={"Con_TimeNudged": ignore}, observe={"Con_TimeNudged": "ii"}),
    dict(name="CL_SetCGameTime", ret="void", builds=["iw5mp_ship"], inputs=list(game_inputs()),
         fakes={"Con_TimeNudged": ignore, "Com_Error": ignore, "CG_RegisterSounds": ignore,
                "UI_CloseAll": ignore, "Con_TimeJumped": ignore, "sub_14021DBD0": ignore,
                "DB_GetLoadedFlags": lambda mu: 0, "Com_ResetFrametime": ignore,
                "CL_Demo_ReadDemoMessage": advance_demo, "CL_Demo_WriteClipCommandsWhenPaused": ignore},
         observe={"Con_TimeNudged": "ii", "Com_Error": "is", "CL_FirstSnapshot": "i", "CL_AdjustTimeDelta": "i",
                  "CL_Demo_ReadDemoMessage": "i", "Com_ResetFrametime": "", "CL_Demo_WriteClipCommandsWhenPaused": "i",
                  "Con_TimeJumped": "ii", "CL_Demo_ShouldReadMultipleNonDeltaSnapshots": "i"}),
]
