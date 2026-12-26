"""The Store's complete command path, including keyboard turning, mouse, map and remote controls.

Exercise CreateCmd through its x64 hidden return buffer. Only aim assist and airburst are modeled.
All command helpers (including the original's own Com_ViewScaleMsec), clocks and key tables are live.
"""
from itertools import product
import random
import struct

from unicorn import x86_const as X
from win32 import Desktop, HWND

CL, UI, CLS = 0x140E1ED70, 0x140E1EB90, 0x141128D10
KEYS = 0x140E1A690
MOUSE2 = 0x1407F60B4 + 201 * 12
SELECTION, SELECTION_STATE = 0x140636E90, 0x1407F6CB4
PLAYBACK = 0x142000000
DESKTOP = Desktop()
rng = random.Random(0xCA1D0)


def setup(i, flags=0, catcher=0, camera=-1, selection=0, state=0, rotate=False):
    # Positive caps, uncapped turns and angles that cross the demo pitch limits.
    frame = rng.choice([1, 7, 16, 33, 200])
    keys = {k: struct.pack("<iI??", 995, rng.randrange(frame + 1), rng.randrange(2), rng.randrange(2))
            for k in range(27)}
    view = (rng.choice([-222.0, -45.0, 0.5, 77.0, 185.0, 270.0]), rng.uniform(-720, 720), -45.0)
    speed = rng.choice([0.001, 0.6, 1.0])
    size = rng.choice([(512, 256), (1024, 3000), (0, 32)])
    loc = [rng.choice([-1.0, 0.0, 0.25, 0.5, 1.0, 1.5]) for _ in range(5)]
    loc[2] = rng.choice([-5, 0, 45.1, 180, 359.9, 360.0, 420.0])
    counts = [rng.choice([0, 1, -1, 35, -59, 3200, -3200]) for _ in range(4)]
    angles = [rng.choice([0.0, -1.0, 75.0, 360.0]) for _ in range(2)]
    dvars = {0x140E1A660: 140.0, 0x140E1A668: 160.0, 0x140E1A670: 1.5, 0x1407E9620: speed,
             0x1411D0AF8: 4.0, 0x1411D0B08: rng.choice([0.0, 0.2]), 0x1411D0B18: 0.022,
             0x1411D0B20: 0.022, 0x1411D0B28: 0.25, 0x1411D0B30: 0.5}

    def run(w):
        w.u32(0x144AC55E4, 1000)
        w.u32(0x140E1EB70, frame)
        w.u32(CLS + 0x118, frame)
        w.f32(CLS + 0x11C, frame / 1000)
        w.f32(0x144AC5658, 0.75)
        w.u8(0x144AC565C, 0)
        for address, val in dvars.items():
            w.ptr(address, w.alloc(bytes(16) + struct.pack("<f", val)))
        for address, val in [(0x1411D0B38, i & 1), (0x1411D0B00, (i >> 1) & 1), (0x140E1A680, 0)]:
            w.ptr(address, w.alloc(bytes(16) + bytes([val])))
        for k, buf in keys.items():
            w.write(KEYS + k * 20 + 8, buf)
        w.u32(UI + 0x54, catcher)
        w.u8(UI + 0x58, 1)
        w.u32(UI + 0x5C, 9)
        w.u32(0x148914780, 6 if i % 3 == 0 else 0)
        w.u8(CL, (i >> 2) & 1)
        w.u32(CL + 12, i % 6)
        w.u32(CL + 20, flags)
        w.u32(CL + 0x3358, 1250 + i)
        w.write(CL + 0x3420, struct.pack("<5i", *counts, (i >> 1) & 1))
        w.u32(CL + 0x3438, i % 3)
        w.write(CL + 0x3444, struct.pack("<3i3f", 25, 17, i & 1, 0.75, *angles))
        w.write(CL + 0x345C, struct.pack("<3f", -0.25, 0.38, 3.0))
        w.u32(CL + 0x34EC, 0x40)
        w.write(CL + 0x34F4, struct.pack("<3f", *view))
        w.u32(0x1411038F0, 2 if camera >= 0 else 0)
        w.ptr(0x1408294B8, PLAYBACK if camera >= 0 else 0)
        w.u32(PLAYBACK + 0x5F10EC, camera)
        w.u32(0x140636EC8, 0)
        w.u32(0x1405BD2B8, selection)
        w.u32(0x1406282AC, frame)
        w.write(0x140636E18, struct.pack("<2f", *size))
        w.write(SELECTION, struct.pack("<5f", *loc))
        w.u32(SELECTION_STATE, state)
        w.u32(MOUSE2, rotate)
    return run


def aim(mu):
    # Put the scaled delta in the yaw, so using frametime_base directly is detectable.
    arg, out = mu.reg_read(X.UC_X86_REG_RCX), mu.reg_read(X.UC_X86_REG_RDX)
    dt, _, pitch, _, _, yaw = struct.unpack("<6f", bytes(mu.mem_read(arg, 24)))
    mu.mem_write(out, struct.pack("<fffHBx", pitch, yaw + dt * 10, 0, 33, 17))


def controls():
    for i in range(128):
        yield {"args": [0, struct.pack("<II36x", 0, rng.getrandbits(32))], "setup": setup(i)}


def selection_inputs():
    for i, (selection, state, rotate) in enumerate(product([0, 1, 128, 129, 256], range(3), range(2))):
        for j in range(4):
            yield {"args": [0, struct.pack("<II36x", 0, rng.getrandbits(32))],
                   "setup": setup(4 * i + j, catcher=24, selection=selection, state=state, rotate=rotate)}


def commands():
    for i, (flags, catcher, camera, selection) in enumerate(product(
            (0, 0x800, 0x80000, 0x80800), (0, 8, 16, 24), (-1, 0, 1, 2), (0, 128, 1))):
        yield {"args": [b"\xCD" * 48, 0],
               "setup": setup(i, flags, catcher, camera, selection, (i // 3) % 3, bool(i & 1))}


def angle_inputs():
    for axis, angle, (lo, hi) in product(range(3), [-100, -30, -0.0, 0, 40, 60, 360, float("nan"), float("inf")],
                                         [(-30, 60), (-88, 88), (40, -10), (0, -0.0), (1, float("nan"))]):
        yield {"args": [0, axis, ("f", lo), ("f", hi)],
               "setup": lambda w, a=axis, x=angle: w.f32(CL + 0x34F4 + a * 4, x)}


def cursor(clip, rect):
    def run(w):
        DESKTOP.reset(client=rect)
        w.ptr(0x148A8D6E0, HWND)
    return {"args": [clip], "setup": run}


CASES = [
    {"name": "CL_ClampViewAngle", "ret": "void", "inputs": list(angle_inputs())},
    {"name": "LocationSelectionInput", "ret": "bool", "inputs": list(selection_inputs()),
     "observe": {"Key_IsDown": "ii", "Key_RemoveCatcher": "ii"}},
    {"name": "CL_RemoteControlMove", "ret": "void", "inputs": list(controls())},
    {"name": "CreateCmd", "ret": "uint64", "inputs": list(commands()),
     "fakes": {"AimAssist_UpdateGamePadInput": aim, "CG_GetAirburstMarkDistance": lambda mu: 0},
     "observe": {"Com_ViewScaleMsec": "f", "CL_ClampViewAngle": "iiff", "CL_MouseMove": "ixf",
                 "CL_FinishMove": "i", "CL_RemoteControlMove": "i", "LocationSelectionInput": "i"}},
    {"name": "sub_1400C7DA0", "ret": "void", "imports": DESKTOP.models(),
     "inputs": [cursor(c, r) for c, r in product([0, 1, -1], [(0, 0, 3840, 2160), (-800, 22, 800, 600)])]},
]
for spec in CASES:
    spec["builds"] = ["iw5mp_ship"]
