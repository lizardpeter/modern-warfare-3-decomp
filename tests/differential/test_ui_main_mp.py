"""UI_RefreshViewport (Store 1402FC8B0, with UI_DrawBuildNumber inlined) against src/ui_mp/ui_main_mp.cpp.

The callees are faked from a fixture and observed: whether the menus are painted, the build number's text, font,
place, size and color, the cursor's rectangle, and the key catcher's removal. Each input varies the menu count, the
connection, the font thresholds around the scaled size, the cursor's conditions and the focused menu.
"""
import struct
from harness import OBJECTS
from unicorn import x86_const as X

UIDC, CONNECTION, ACTIVE_MENU = 0x14890FF80, 0x140E1EBEC, 0x148914780
DVARS = {"size": 0x14890FE68, "location": 0x14890FE60, "small": 0x14889E400, "big": 0x14889E408,
         "extra": 0x14889E410}
FONTS = (0x14889E550, 0x14889E558, 0x14889E570, 0x14889E578)
CURSOR_MATERIAL = 0x14889E518
PLACEMENT = OBJECTS + 0x100
FIX = OBJECTS + 0x200  # Menu_Count, disconnected-all, bypass, sub_1400C42A0, catcher, focused, splitscreen scale
TEXT = OBJECTS + 0x300


def fixture(i):
    return lambda mu: struct.unpack("<Q", mu.mem_read(FIX + 8 * i, 8))[0]


def splitscreen(mu):
    return struct.unpack("<f", mu.mem_read(FIX + 8 * 6, 4))[0]


def va(mu):
    fmt = bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RCX), 8)).split(b"\0")[0]
    version = bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RDX), 8)).split(b"\0")[0]
    assert fmt == b"%s.%i", fmt
    text = version + b"." + str(mu.reg_read(X.UC_X86_REG_R8) & 0xffffffff).encode() + b"\0"
    mu.mem_write(TEXT, text)
    return TEXT


def setup(count=1, all_disconnected=1, connection=0, size=0.5, small=0.4, big=0.5, extra=0.7, scale=1.0,
          cursor=1, bypass=0, active=0, c42=1, catcher=1, focused=1):
    def init(w):
        w.u32(UIDC, 0)
        w.f32(UIDC + 0x10, 320.0)
        w.f32(UIDC + 0x14, 240.0)
        w.u32(UIDC + 0x1C, cursor)
        w.u32(CONNECTION, connection)
        w.u32(ACTIVE_MENU, active)
        for i, (name, address) in enumerate(DVARS.items()):
            dvar = OBJECTS + 0x400 + 0x40 * i
            w.u64(address, dvar)
            value = {"size": size, "location": 600.0, "small": small, "big": big, "extra": extra}[name]
            w.f32(dvar + 0x10, value)
            w.f32(dvar + 0x14, 700.0 if name == "location" else 0.0)
        for i, address in enumerate(FONTS):
            w.u64(address, OBJECTS + 0x800 + 0x10 * i)
        w.u64(CURSOR_MATERIAL, OBJECTS + 0x900)
        w.write(PLACEMENT, struct.pack("<4f", 1.5, 1.25, 2.0, 1.75))
        w.write(FIX, struct.pack("<6Q", count, all_disconnected, bypass, c42, catcher, focused))
        w.f32(FIX + 8 * 6, scale)
    return {"args": [0], "setup": init}


inputs = [setup()]
for count in (0, 1):
    for all_disconnected in (0, 1):
        for connection in (0, 9):
            inputs.append(setup(count=count, all_disconnected=all_disconnected, connection=connection))
for size, scale in ((0.3, 1.0), (0.45, 1.0), (0.5, 1.0), (0.6, 1.0), (0.7, 1.0), (0.9, 1.0), (0.5, 1.5),
                    (float("nan"), 1.0)):
    inputs.append(setup(size=size, scale=scale))
for cursor, bypass, active, c42, catcher in ((0, 0, 0, 1, 1), (1, 1, 0, 1, 1), (1, 0, 6, 0, 1), (1, 0, 6, 1, 1),
                                             (1, 0, 0, 1, 0)):
    inputs.append(setup(cursor=cursor, bypass=bypass, active=active, c42=c42, catcher=catcher))
for focused, catcher in ((0, 1), (0, 0)):
    inputs.append(setup(focused=focused, catcher=catcher, count=0))

CASES = [
    {"name": "UI_RefreshViewport", "ret": "void", "builds": ["iw5mp_ship"],
     "fakes": {"Menu_Count": fixture(0), "Menu_PaintAll": lambda mu: 0, "sub_1400B4EF0": fixture(1),
               "ScrPlace_GetActivePlacement": lambda mu: PLACEMENT, "sub_1400B48F0": splitscreen,
               "getBuildNumberAsInt": lambda mu: 3, "va": va, "UI_DrawText": lambda mu: 0,
               "UI_DrawHandlePic": lambda mu: 0, "Dvar_GetBool": fixture(2), "sub_1400C42A0": fixture(3),
               "Key_IsCatcherActive": fixture(4), "Menu_GetFocused": fixture(5), "Key_RemoveCatcher": lambda mu: 0,
               "sub_14001DC20": lambda mu: 0},
     "observe": {"Menu_Count": "q", "Menu_PaintAll": "q", "ScrPlace_GetActivePlacement": "i",
                 "UI_DrawText": "qsiqffiifqi", "UI_DrawHandlePic": "qffffiiqq", "Dvar_GetBool": "s",
                 "sub_1400C42A0": "i", "Key_IsCatcherActive": "ii", "Menu_GetFocused": "q",
                 "Key_RemoveCatcher": "ii", "sub_14001DC20": "i"},
     "inputs": inputs},
]
