"""Keyboard input and command assembly on the Store client.

Seed physical key bindings independently of active/wasPressed to check duplicate and mismatched
events, including the second release of a shared button. Movement consumes actual key times,
with keyboard, stance and ADS state at the executable's addresses.
"""
from itertools import product
import random
import struct

KEYS = 0x140E1A690
CLOCK, FRAME = 0x144AC55E4, 0x140E1EB70
CL, UI, CLS = 0x140E1ED70, 0x140E1EB90, 0x141128D10
BYPASS = 0x140E1A680
STATE = {}
rng = random.Random(0xC9480)


def button(a=0, b=0, start=0, elapsed=0, active=False, pressed=False):
    return struct.pack("<iiII??2s", a, b, start, elapsed, active, pressed, b"\xCA\xFE")


def command(bits):
    return struct.pack("<II", 17, bits) + bytes(range(8, 44))


def key_events():
    for (a, b), key, (active, pressed) in product(
            [(0, 0), (41, 0), (0, 42), (41, 42), (41, 41)], [41, 42, -1, 0],
            [(True, False), (False, True), (False, False)]):
        for t, frame in [(0, 17), (0, 0xFFFFFFFF), (109, 15), (99, 8)]:
            buf = button(a, b, 100, 0xFFFFFFF8, active, pressed)
            yield {"args": [buf, key, t], "setup": lambda w, f=frame: w.u32(FRAME, f)}


def key_state():
    for frame, elapsed, (active, start, now) in product(
            [0, 1, 17, 200, 0x80000003, 0xFFFFFFFF], [0, 1, 16, 17, 18, 0x7FFFFFFF, 0x80000000, 0xFFFFFFFF],
            [(False, 77, 78), (True, 0, 10), (True, 9, 3), (True, 0xFFFFFFFB, 2), (True, 6, 13)]):
        def setup(w, frame=frame, now=now):
            w.u32(FRAME, frame)
            w.u32(CLOCK, now)
        yield {"args": [button(2, 3, start, elapsed, active, True)], "setup": setup}


def stances(set_stance):
    for prone, down, value in product([0, 1], [0, 1], [0, 1, 2] if set_stance else [0]):
        def setup(w, prone=prone, down=down):
            w.u32(CL + 0x3438, 2)
            w.write(KEYS + 23 * 20, button(active=prone, pressed=not prone))
            w.write(KEYS + 11 * 20, button(active=down, pressed=not down))
        yield {"args": [0, value] if set_stance else [0], "setup": setup}


def moves():
    # Cover the exact hold-time threshold, simultaneous temporary keys and both ends of a timer wrap.
    for i in range(320):
        now, delta = rng.choice([12, 1200, 0x80000010]), rng.choice([-1, 299, 300, 301, 0x7FFFFFFF])
        stance = struct.pack("<?3xiiI", i & 1, rng.randrange(3), rng.randrange(3), (now - delta) & 0xFFFFFFFF)
        keys = {}
        for k in (0, 1, 2, 3, 6, 7, 8, 9, 11, 23, 26):
            active = rng.random() < (0.18 if k in (11, 23) else 0.5)
            keys[k] = button(k + 1, 0, (now - rng.randrange(20)) & 0xFFFFFFFF, rng.randrange(19),
                             active, rng.randrange(2))

        def setup(w, now=now, stance=stance, keys=keys, ads=(i >> 1) & 1):
            w.u32(CLOCK, now)
            w.u32(FRAME, 17)
            w.u8(CL, ads)
            w.write(CL + 0x3434, stance)
            for k, buf in keys.items():
                w.write(KEYS + k * 20, buf)

        yield {"args": [0, command(rng.choice([0, 0xFFFFFFFF, rng.getrandbits(32)]))], "setup": setup}


def buttons():
    # Isolate every button, then combine them under each UI and player-state gate.
    for i in range(180):
        menu, bypass, catchers = rng.choice([0, 6, 7]), rng.randrange(2), rng.choice([0, 1, 0x10, 0x100])
        conn, pm = rng.choice([5, 6, 9]), rng.randrange(7)
        if i < 60:
            flags = {i // 2: bytes((i & 1, 1 - (i & 1)))}
            conn, pm = 9, 3
        else:
            flags = {k: bytes((rng.randrange(2), rng.randrange(2))) for k in range(30)}

        def setup(w, menu=menu, bypass=bypass, catchers=catchers, conn=conn, pm=pm, flags=flags):
            STATE["menu"] = menu
            w.ptr(BYPASS, w.alloc(bytes(16) + bytes([bypass])))
            w.u32(UI + 0x54, catchers)
            w.u32(UI + 0x5C, conn)
            w.u32(CL + 12, pm)
            for k, pair in flags.items():
                w.write(KEYS + k * 20 + 16, pair)
        yield {"args": [0, command(0 if i < 60 else rng.getrandbits(32))], "setup": setup}


def finish():
    for i in range(128):
        angles = [(0, 180, -180), (-360, 360, 720), (0.5 * 360 / 65536, -0.5 * 360 / 65536, -0.0),
                  (float("inf"), -float("inf"), float("nan"))]
        view = angles[i] if i < len(angles) else [rng.uniform(-900, 900) for _ in range(3)]
        kick = [0] * 3 if i < len(angles) else [rng.uniform(-4, 4) for _ in range(3)]
        weapon = struct.pack("<III", rng.getrandbits(32), rng.getrandbits(32), rng.choice([0, 1, 0x100]))
        extra = rng.choice([0, 0x400000, rng.getrandbits(32)])

        def setup(w, view=view, kick=kick, weapon=weapon, extra=extra, time=i - 1):
            w.u32(CL + 0x3358, time)
            w.write(CL + 0x3444, weapon)
            w.write(CL + 0x345C, struct.pack("<3f", *kick))
            w.u32(CL + 0x34EC, extra)
            w.write(CL + 0x34F4, struct.pack("<3f", *view))

        yield {"args": [0, command(rng.getrandbits(32))], "setup": setup}


def case(name, inputs, ret="void", **kwargs):
    return dict(name=name, ret=ret, inputs=list(inputs), builds=["iw5mp_ship"], **kwargs)


CASES = [
    case("IN_KeyDown", key_events()),
    case("IN_KeyUp", key_events()),
    case("CL_KeyState", key_state(), "float"),
    case("IN_IsTempStanceKeyActive", stances(False), "bool"),
    case("CL_SetStance", stances(True)),
    case("CL_KeyMove", moves()),
    case("CL_CmdButtons", buttons(), fakes={"UI_GetActiveMenu": lambda mu: STATE["menu"]},
         observe={"UI_GetActiveMenu": "i"}),
    case("CL_FinishMove", finish(), observe={"sub_14001DC20": "i"}),
    case("CL_ClearKeys", [{"args": [0], "setup": lambda w: w.write(KEYS, b"\xDD" * 600)}]),
    case("CL_SyncGpu", [[0], [0x1234], [("q", 0x140012345)]],
         fakes={"R_SyncGpu": lambda mu: None}, observe={"R_SyncGpu": "q"}),
]

for name in ("CL_CreateCmdsDuringConnection", "CL_CreateCmdsNoActiveFrame"):
    CASES.append(case(name, [{"args": [0], "setup": lambda w, state=s: w.u32(UI + 0x5C, state)}
                             for s in [-1, 0, 4, 5, 6, 7, 8, 9, 10, 11]],
                      fakes={"R_SyncGpu": lambda mu: None, "CL_CreateNewCommands": lambda mu: None},
                      observe={"R_SyncGpu": "q", "CL_CreateNewCommands": "i"}))
