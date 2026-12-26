"""Client prediction, command history, time reset and the CGame boundary in the Store executable."""
from itertools import product
import random
import struct
from unicorn import x86_const as X

CL, UI, CLS = 0x140E1ED70, 0x140E1EB90, 0x141128D10
CMD_NUMBER = CL + 0x4B00
SIZES = [(0, 0), (1, 2), (640, 480), (1920, 1080), (3440, 1440), (7680, 2160)]
SCALES = [-2.5, -0.0, 0.0, 0.5, 1.0, 16 / 9, float("inf"), float("nan")]
STATES = [-1, 0, 1, 2, 3, 4, 7, 8, 9, 10]
rng = random.Random(0xC6750)


def screen(args):
    for (width, height), ratio in product(SIZES, SCALES):
        def setup(w, width=width, height=height, ratio=ratio):
            w.write(CLS + 0x188, struct.pack("<ii", width, height))
            w.write(CLS + 0x1A8, struct.pack("<fff", ratio, 9, -ratio))
        yield dict(args=args, setup=setup)


def history():
    for current, age in product([0, 1, 127, 128, 497, 0x7FFFFFFE, -0x80000000], [-1, 0, 1, 126, 127, 128, 129]):
        number = (current - age) & 0xFFFFFFFF
        slot = CL + 0x3500 + 44 * (number & 127)

        def setup(w, current=current, slot=slot, command=rng.randbytes(44)):
            w.u32(CMD_NUMBER, current)
            w.write(slot, command)
        yield dict(args=[0, number, b"\xAA" * 44], setup=setup)


def prediction():
    for angle in SCALES + [rng.uniform(-360, 360) for _ in range(32)]:
        def setup(w, time=rng.getrandbits(32), previous=rng.randbytes(188)):
            w.u32(CL + 0x3358, time)
            w.write(CL + 0x3444, previous)
        yield dict(args=[0, rng.randbytes(0x20C), rng.randbytes(8), ("f", angle)], setup=setup)


def reset_time():
    # Divergent snapshot clocks, partially filled time buffers and rollovers.
    for count, (time, real) in product([0, 1, 4, 9, 10], [(0, 0), (10, 25), (455, 234), (0x80000000, 120)]):
        def setup(w, count=count, time=time, real=real, previous=rng.randbytes(0x4B04 - 0x331C)):
            w.write(CL + 0x331C, previous)
            w.u32(CL + 0x3344, time)
            w.u32(CLS + 0x120, real)
            w.ptr(0x1411D0AD8, w.alloc(struct.pack("<16xi", count)))
        yield dict(args=[0], setup=setup)


def ui(args):
    for bits in range(16):
        yield dict(args=args, setup=lambda w, n=bits: w.write(UI, bytes((n >> i) & 1 for i in range(4))))


def states():
    for state in STATES:
        yield dict(args=[0], setup=lambda w, s=state: w.u32(UI + 0x5C, s))


def world():
    for running, name in product([0, 1], [b"test\0", b"maps/mp/example.d3dbsp\0"]):
        yield dict(args=[name], setup=lambda w, r=running: w.ptr(0x144AC55F8, w.alloc(bytes(16) + bytes([r]))))


def case(name, inputs, ret="void", calls=None, **kwargs):
    if calls:
        kwargs.update(fakes={callee: lambda mu: None for callee in calls}, observe=calls)
    return dict(name=name, ret=ret, inputs=list(inputs), builds=["iw5mp_ship"], **kwargs)


CASES = [
    case("CL_GetScreenDimensions", screen([bytes(4)] * 3)),
    case("CL_GetScreenAspectRatioDisplayPixel", screen([]), "float"),
    case("CL_GetUserCmd", history(), "int", calls={"Com_Error": "isii"}),
    case("CL_GetCurrentCmdNumber", [dict(args=[0], setup=lambda w, n=n: w.u32(CMD_NUMBER, n))
                                    for n in [0, 127, 128, 129, 0xFFFFFFFF, 0x80000000]], "int"),
    case("CL_GetCurrentSnapshotNumber", [dict(args=[0, bytes(4), bytes(4)],
                                             setup=lambda w, b=rng.randbytes(12): w.write(CL + 0x331C, b))
                                         for _ in range(20)]),
    case("CL_SetUserCmdWeapons", [[0, weapon, offhand, alt] for weapon, offhand, alt in
                                  product([0, 555, -1], [2, 0, 222], [0, 1, 256, -1])],
         observe={"sub_14001DC20": "i"}),
    case("CL_SetUserCmdAimValues", [[0, rng.randbytes(12)] for _ in range(20)]),
    case("CL_SetUserCmdPlayer", prediction()),
    case("CL_SetUserCmdVehicle", [[0, rng.randbytes(72)] for _ in range(20)]),
    case("CL_SetFOVSensitivityScale", [[0, ("f", scale)] for scale in SCALES]),
    case("CL_SetExtraButtons", [dict(args=[0, n], setup=lambda w, v=v: w.u32(CL + 0x34EC, v))
                                for n, v in product([0, 4, 12, 0x80000000], [0, 8, 0xFFFFFF, 0xFFFFFFFF])]),
    case("CL_CM_LoadMap", world(), calls={"CM_LoadMap": "s", "CM_LinkWorld": "", "Com_LoadWorld": "s"}),
    case("CL_ShutdownCGame", ui([0]), calls={"CG_Shutdown": "i"}),
    case("CL_GetConfigString", [dict(args=[i], setup=lambda w, i=i, n=n: w.u32(0x141169A80 + 4 * i, n))
                                for i, n in product([0, 1, 18, 218, 0xF23], [0, 1, 42, 0x1FFFF])], "uint64"),
    case("CL_CapTurnRate", [[0, ("f", a), ("f", b)] for a, b in product(SCALES, repeat=2)]),
    case("CL_SetViewAngles", [[0, rng.randbytes(12)] for _ in range(20)]),
    case("CL_SyncTimes", states(), calls={"CL_FirstSnapshot": "i"}),
    case("CL_StartLoading", ui([]), calls={"CL_InitRenderer": "", "CL_StartHunkUsers": ""}),
    case("CL_ResetServerTimeDelta", reset_time()),
    case("CL_SetADS", [[0, 0], [0, 1]]),
    case("CL_IsCgameInitialized", ui([0]), "int"),
    case("CL_AnyLocalClientsRunning", ui([]), "bool"),
    case("CL_IsFirstActiveLocalClient", [[n] for n in [-1, 0, 1, 2, 255, 256]], "bool"),
    case("CL_IsLocalClientDisconnected", states(), "int"),
]

# A fake translator covers both the translated text and the unlocalized fallback.


def translate(mu):
    text = mu.reg_read(X.UC_X86_REG_RCX)
    # The part after the marker is also a valid C string in the argument buffer.
    return text + 1 if bytes(mu.mem_read(text, 1)) == b"!" else 0


def load_zone(mu):
    zone = mu.reg_read(X.UC_X86_REG_RCX)
    assert struct.unpack("<Qii", bytes(mu.mem_read(zone, 16))) == (0, 0, 0x18)


def first_snapshot():
    for flags, zones, snap in product([0, 2, 6, 8], [0, 8, 0xF0, 0xFF], [0, 65535]):
        def setup(w, flags=flags, zones=zones, snap=snap):
            w.u32(CL + 0x3318, flags)
            w.u32(CL + 0x331C, snap)
            w.u32(CL + 0x3344, snap + 23)
            w.u32(CLS + 0x120, 3535)
            w.u32(UI + 0x5C, 8)
            w.u8(0x1411037DC, 1)
            w.u8(0x140E1EB8E, 1)
            w.ptr(0x1411D0AD8, w.alloc(struct.pack("<16xi", 4)))
            w.u32(0x1417FEEC8, zones)
        yield dict(args=[0], setup=setup)


CASES += [
    case("CL_SubtitlePrint", [[0, text, duration, width] for text, duration, width in
                              product([b"!translated\0", b"literal\0", b"\0"], [0, 100, -1], [0, 60, 420])],
         fakes={"SEH_StringEd_GetString": translate, "CL_ConsolePrint": lambda mu: None},
         observe={"SEH_StringEd_GetString": "s", "CL_ConsolePrint": "iisiii"}),
    case("CL_ArchiveClientStateMP", [[0, bytes(16)], [0, ("q", 0x142100000)]],
         calls={"CG_ArchiveState": "iq", "AimAssist_ArchiveState": "iq", "RB_Query_Archive": "q",
                "FX_Archive": "iq", "Glass_Archive": "q", "R_ArchiveFogState": "q", "VehicleCl_Archive": "iq"}),
    case("CL_FirstSnapshot", first_snapshot(),
         fakes={"CG_RegisterSounds": lambda mu: None, "UI_CloseAll": lambda mu: None,
                "Con_TimeJumped": lambda mu: None, "sub_14021DBD0": lambda mu: None, "DB_LoadXAssets": load_zone},
         observe={"CG_RegisterSounds": "", "UI_CloseAll": "i", "CL_ResetServerTimeDelta": "i",
                  "sub_14001DC20": "ii", "Con_TimeJumped": "ii", "sub_14021DBD0": "i",
                  "DB_GetLoadedFlags": "", "DB_LoadXAssets": "xii"}),
]
