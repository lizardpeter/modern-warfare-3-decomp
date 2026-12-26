"""Compare the Store's front-end 2D command records and allocation state byte for byte.

Use an image address for both the command list and payload: the harness journals
the writes, including the exact past-the-header fields touched. A failed noncritical
allocation must clear lastCmd without changing either counter or the payload.
"""
import random
import struct

from harness import SCRATCH

CASES = []
FRAME = 0x144440C00
LIST = 0x144760D00
PAYLOAD = FRAME + 0x10000
VIEW = FRAME + 0x20000
WORLD = SCRATCH + 0x8000
WHITE, PIC, FX = SCRATCH + 0x100, SCRATCH + 0x200, SCRATCH + 0x300
FONT = SCRATCH + 0x400
COLOR = struct.pack("<4f", 0.1, 0.3, 0.9, 0.71)
GLOW = struct.pack("<4f", -0.5, 1.0, 2.5, 0.85)
GLOWS = (0, bytes(16), GLOW)
VERTS = struct.pack("<8f", -33.25, 0.125, 1.25, -0.0, 6.0, 99.0, -1.0, 0.5)
RECT = [("f", x) for x in (0.25, -1.0, 458.0, 127.375)]
UV = [("f", x) for x in (0.125, -0.25, 1.5, 0.75)]
STYLES = (0, 3, 6, 7, 8, 9, 10, 128, 132, -1)


def case(name, inputs, ret="void", **extra):
    CASES.append(dict(name=name, inputs=list(inputs), ret=ret, builds=["iw5mp_ship"], **extra))


def setup_material(w, address, mode):
    # Separate technique-set and remap pointers. Only the latter has the
    # techniques consulted by the stretch picture and text effect commands.
    shared = mode in ("default", "textures", "constants")
    tech = (WHITE if shared else address) + 0x1000
    remap = tech + 0x1000
    w.ptr(address, w.cstr(("material_%X" % address).encode()))
    w.u8(address + 0x59, 0x10 if mode == "flag" else 0)
    w.ptr(address + 0x60, tech)
    w.ptr(address + 0x68, 1234 if mode != "textures" else 1235)
    w.ptr(address + 0x70, 4321 if mode != "constants" else 4322)
    w.ptr(tech + 0x10, remap)
    if mode in ("lit5", "default"):
        w.ptr(remap + 0x40, 0x1234)
    if mode == "lit9":
        w.ptr(remap + 0x60, 0x9876)


def sample(args, room=512, mode="basic", second="basic", used=28, critical=12, reserved=False):
    def setup(w):
        w.ptr(0x144431AD8, WHITE)
        setup_material(w, WHITE, "white")
        setup_material(w, PIC, mode)
        setup_material(w, FX, second)
        w.ptr(0x144440B98, LIST)
        w.u32(0x144440B8C, used + room + (0 if reserved else 0x2000 - critical))
        w.write(LIST, struct.pack("<QiiQ", PAYLOAD, used, critical, 0x123456789))
        w.write(PAYLOAD + used, b"\xcd" * 160)
    return {"args": args, "setup": setup}


def frame(index):
    def setup(w):
        w.ptr(0x144440B80, FRAME)
        w.u32(FRAME + 0x419E8, index)
        w.u32(FRAME + 0x41A30, index)
        w.ptr(FRAME + 0x41A40, VIEW)
        w.ptr(0x144440B98, LIST)
        w.write(LIST, struct.pack("<QiiQ", PAYLOAD, 12 + index * 4, 0, 0))
    return {"args": [], "setup": setup}


def sun(last, bits):
    def setup(w):
        w.ptr(0x144431BB0, WORLD)
        w.u32(WORLD + 0x28, last)
        w.write(FRAME + 0x41974, bits.to_bytes(32, "little"))
    return {"args": [FRAME], "setup": setup}


case("R_AllocViewParms", (frame(i) for i in range(4)), "uint64")
case("R_BeginDisplayCmdList2D", (frame(i) for i in range(4)))
case("R_AnySunHasShadowMap",
     (sun(last, bits) for last in (0, 1, 30, 31, 32, 33, 142, 255)
      for bits in (0, 1, 2, 1 << 31, 1 << 32, 1 << 33, (1 << 120) | (1 << 175), 1 << 255)), "bool")
case("RB_IsInRemoteScreenUpdate", ({"args": [], "setup": lambda w, i=i: w.u8(0x14442F44A, i)} for i in (0, 1)), "int")

rng = random.Random(0x208CD0)
colors = [0, COLOR, GLOW, bytes(16), struct.pack("<4f", -0.0, 0.5, 0.999, 1.001),
          struct.pack("<4f", float("inf"), float("nan"), -float("inf"), 1e18)]
colors += [struct.pack("<4f", *((n + i + 0.5) / 255.0 for i in range(4))) for n in range(0, 256, 4)]
colors += [rng.randbytes(16) for _ in range(48)]
case("R_ConvertColorToBytes", ([color, b"\xcc" * 4] for color in colors))
modes = ("basic", "flag", "lit5", "lit9", "default", "textures", "constants")
case("Material_IsDefault", (sample([m], mode=mode) for m in (WHITE, PIC) for mode in modes), "bool")
case("Material_RegisterHandle", (sample([s + b"\0", track]) for s in (b"", b"white", b"ui/icon") for track in (-1, 1)),
     "uint64", fakes={"DB_FindXAssetHeader": lambda mu: PIC}, observe={"DB_FindXAssetHeader": "isi"})

# These critical commands check for space only in the allocator. Exercise
# exact-fit and the reserved space, without asking either side to fault.
for name, size, args in (
    ("R_AddCmdSetScissorRect", 20, [-2, 83, 0, 721]),
    ("R_AddCmdClearScreen", 28, [0x103, COLOR, ("f", 0.375), 254]),
    ("R_AddCmdSaveScreen", 8, [-3]),
    ("R_AddCmdSaveScreenSection", 24, UV + [15]),
    ("R_AddCmdEndOfList", 4, []),
    ("R_AddCmdClearScissorRect", 4, []),
):
    room_sizes = [size, size + 4, 0x3000] + ([size - 1, 0] if size == 4 else [])
    case(name, (sample(args, room, used=used, critical=used // 2, reserved=True)
                for room in room_sizes for used in (0, 8, 28)))

for name, size, variants in (
    ("R_AddCmdProjectionSet2D", 8, [[]]),
    ("R_AddCmdSetCodeConstant", 24, [[index] + RECT for index in (0, 55, 0xFFFFFFFF)]),
    ("R_AddCmdBlendSavedScreenShockBlurred", 28, [[fade] + UV + [11] for fade in (-1, 0, 1, 200)]),
    ("R_AddCmdBlendSavedScreenShockFlashed", 32, [RECT[:2] + UV]),
):
    case(name, (sample(args, room) for args in variants for room in (0, size - 1, size, 500)))

for name, size, prefix in (
    ("R_AddCmdDrawStretchPic", 56, RECT + UV),
    ("R_AddCmdDrawStretchPicFlipST", 56, RECT + UV),
    ("R_AddCmdDrawStretchPicRotateXY", 56, RECT + UV + [("f", -478.6)]),
    ("R_AddCmdDrawStretchPicRotateST", 72, RECT + UV + RECT + [("f", 724.5)]),
    ("R_AddCmdDrawQuadPic", 56, [VERTS]),
    ("R_AddCmdDrawQuadPicST", 72, [VERTS] + UV),
):
    case(name, (sample(prefix + [color, mat], room, mode)
                for mode in modes for color, mat in ((0, 0), (COLOR, PIC)) for room in (size - 1, size, size + 4)))


def text_args(text, style, color=COLOR):
    return [text + b"\0", 6, FONT] + RECT + [("f", -32.75), color, style]


def console_args(count, style):
    return [b"abcdefghijklmnop", 16, 12, count, FONT] + RECT + [COLOR, style]


def cursor_inputs():
    for index, style in enumerate(STYLES):
        text = b"abcdefghij"[:index]
        for room in (95, 96, 100, 108):
            for cursor in (-1, 0, 3):
                yield sample(text_args(text, style, 0 if index == 4 else COLOR) + [cursor, 0xF1], room)


case("AddBaseDrawTextCmd", cursor_inputs(), "uint64")
case("R_AddCmdDrawTextWithCursor", cursor_inputs())
case("R_AddCmdDrawText", (sample(text_args(s, style), room) for s in (b"", b"abc", b"subtitle") for style in STYLES
                          for room in (96, 128)))
case("R_AddCmdDrawTextSubtitle",
     (sample(text_args(b"subtitle", 6) + [glow, cinematic], room)
      for glow in GLOWS for cinematic in (0, 1) for room in (100, 104)))
for name in ("AddBaseDrawConsoleTextCmd", "R_AddCmdDrawConsoleText"):
    case(name, (sample(console_args(count, style), room) for count in (0, 1, 3, 4, 5, 16) for style in STYLES
                for room in (96, 112)), "uint64" if name.startswith("AddBase") else "void")
case("R_AddCmdDrawConsoleTextSubtitle",
     (sample(console_args(count, 8) + [glow], room) for count in (0, 4, 7) for glow in GLOWS for room in (96, 112)))


def effects(console):
    for mode, second in (("basic", "basic"), ("lit5", "basic"), ("basic", "lit9"), ("flag", "default")):
        for glow in GLOWS:
            for first, last, birth in ((0, 0, 1), (0, FX, 1), (PIC, FX, 0), (PIC, FX, -100)):
                times = [birth, 40, 1000, 250]
                if console:
                    args = console_args(7, 128) + [glow] + times + [first, last]
                else:
                    args = text_args(b"pulse", 132) + [glow, first, last] + times
                for room in (96, 100):
                    yield sample(args, room, mode, second)


for name in ("R_AddCmdDrawTextWithEffects", "R_AddCmdDrawConsoleTextPulseFX"):
    case(name, effects("Console" in name), fakes={"R_WarnOncePerFrame": lambda mu: None},
         observe={"R_WarnOncePerFrame": "isq"})
