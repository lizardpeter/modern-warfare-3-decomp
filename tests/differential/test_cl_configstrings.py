"""Store config string compaction, server ID propagation and codinfo timer translation."""
from itertools import product
import struct

from unicorn import x86_const as X

STATE, TEXT, COUNT = 0x141169A80, 0x14116D710, 0x14118D710
CMD, CLIENT_ID = 0x144AA87B0, 0x140E220D8
PLAYBACK = 0x142000000
CONSTRUCT = "??0LargeLocal@@QEAA@H@Z"
DESTRUCT = "??1LargeLocal@@QEAA@XZ"


def populate(w, identifier):
    # The replacement walks by index, independent of the original strings' byte order.
    data = bytearray(b"\0")
    for index, text in [(0xF23, "tail"), (18, "name"), (218, "value"), (0, "start"), (3, identifier)]:
        w.u32(STATE + index * 4, len(data))
        data.extend(text.encode("ascii") + b"\0")
    w.write(TEXT, data)
    w.u32(COUNT, len(data))


def modify(args, depth=0, same_id=True):
    def setup(w):
        populate(w, "913")
        w.u32(CLIENT_ID, 913 if same_id else 0)
        w.u32(STATE - 4, 913)
        w.u32(CMD, depth)
        w.u32(CMD + 0x44 + 4 * depth, len(args))
        argv = b"".join(struct.pack("<Q", w.cstr(arg)) for arg in args)
        w.ptr(CMD + 0x68 + depth * 8, w.alloc(argv))
    return dict(args=[0], setup=setup)


def modifications():
    for depth, same in product([0, 7], [False, True]):
        yield modify(["cs", "3", "913"], depth, same)
        yield modify(["cs", "3", " -42 "], depth, same)
        yield modify(["cs", "18", "name"], depth, same)
    for index, value in [(0, "first"), (1, "new"), (18, "na"), (218, "value2"), (0xF23, "")]:
        yield modify(["cs", str(index), value])
    yield modify(["cs", "18"])
    yield modify(["cs"])


def timers():
    for available, clipped in product([False, True], repeat=2):
        def setup(w, a=available, c=clipped):
            w.ptr(0x1408294B8, PLAYBACK if a else 0)
            w.u8(0x141103900, c)
            w.write(PLAYBACK + 0x51E554, struct.pack("<ii", 500, 100))
        for name, value in product(["UI_BOMBTIMER_A", "ui_bombtimer_b", "ui_bomb_timer_endtime",
                                     "ui_nuke_end_milliseconds", "other"], ["0", "-3", "abc", "398", "1001"]):
            yield dict(args=[name.encode() + b"\0", value.encode() + b"\0"], setup=setup)


def format_time(mu):
    value = struct.unpack("<i", struct.pack("<I", mu.reg_read(X.UC_X86_REG_EDX)))[0]
    mu.mem_write(0x30000000, str(value).encode() + b"\0")
    return 0x30000000


CASES = [
    dict(name="CL_ServerIdChanged", ret="void", builds=["iw5mp_ship"],
         inputs=[dict(args=[0], setup=lambda w, s=s: populate(w, s)) for s in
                 ["", "0", "-1", "  +123", "9abc", "2147483647", "2147483648", "-2147483649"]]),
    dict(name="CL_ConfigstringModified", ret="void", builds=["iw5mp_ship"], inputs=list(modifications()),
         fakes={CONSTRUCT: lambda mu: mu.reg_read(X.UC_X86_REG_RCX), DESTRUCT: lambda mu: None,
                "GetBuf@LargeLocal": lambda mu: 0x30004000},
         observe={CONSTRUCT: "xi", "GetBuf@LargeLocal": "x", DESTRUCT: "x", "CL_ServerIdChanged": "i"}),
    dict(name="CL_Demo_GetAdjustedTimeForCodInfoDvar", ret="cstr", builds=["iw5mp_ship"],
         inputs=list(timers()), fakes={"va": format_time}, observe={"va": "si", "I_stricmp": "ss"}),
]
