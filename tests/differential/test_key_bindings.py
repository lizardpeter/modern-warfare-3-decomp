"""Store key table, name and binding lookups and release dispatch."""
from itertools import product
import struct

from harness import TLS_BLOCK

PLAYER, KEYS = 0x1407F5F90, 0x1407F60B4
CATCHERS, HUD = 0x140E1EBE4, 0x140E1EBE8
UI_STARTED, CG_INIT = 0x141128E24, 0x140E1EB92
MENU = 0x148914780
STATE = {}
CASES = []


def case(name, inputs, ret="void", **kwargs):
    CASES.append(dict(name=name, inputs=list(inputs), ret=ret, builds=["iw5mp_ship"], **kwargs))


def value(args, address, x):
    return {"args": args, "setup": lambda w: w.u32(address, x)}


case("Key_GetOverstrikeMode", [value([0], PLAYER + 0x11C, x) for x in [-1, 0, 1, 42]], "int")
case("Key_SetOverstrikeMode", [[0, x] for x in [-1, 0, 1, 42]])
case("UI_GetActiveMenu", [value([0], MENU, x) for x in (0, 1, 6, 12, 32)], "int")


def key(k, down, binding):
    return {"args": [0, k], "setup": lambda w: w.write(KEYS + max(0, k) * 12, struct.pack("<iii", down, 7, binding))}


case("Key_IsDown", [key(k, down, 48) for k, down in product([-1, 0, 10, 201, 255], [-1, 0, 1, 256])], "int")
case("Key_GetBinding", [key(k, 0, binding) for k, binding in product([0, 10, 201, 255], [0, 1, 75, 90])], "int")


def catcher(mask, current, hud):
    def setup(w):
        w.u32(CATCHERS, current)
        w.u8(HUD, hud)
    return {"args": [0, mask], "setup": setup}


for name in ("Key_IsCatcherActive", "Key_AddCatcher", "Key_RemoveCatcher", "Key_SetCatcher"):
    case(name, [catcher(mask, current, hud) for mask, current, hud in product(
        (0, 1, 8, 16, ~16, -1, 0x80000000), (0, 1, 16, 17, 0x80000010), range(2))],
        "bool" if name == "Key_IsCatcherActive" else "void")


def keynames():
    for k in [-2, -1, *range(256), 256]:
        for translate, language in [(0, 1), (1, 0), (1, 1)]:
            def setup(w, language=language):
                STATE["language"] = language
                w.write(0x1407F8FC4, b"\xCC" * 5)
            yield {"args": [k, translate], "setup": setup}


case("Key_KeynumToString", keynames(), "cstr", fakes={"SEH_GetCurrentLanguage": lambda mu: STATE["language"]},
     observe={"SEH_GetCurrentLanguage": ""})


def set_binding(keynum, binding, ready, flags):
    def setup(w):
        w.u8(TLS_BLOCK + 0x40, ready)
        w.u32(TLS_BLOCK + 0x28, flags)
        w.u32(KEYS + 8 + max(0, keynum) * 12, 74)
    return {"args": [0, keynum, binding], "setup": setup}


case("Key_SetBinding", [set_binding(k, b, ready, flags) for k, b, ready, flags in product(
     (-1, 0, 32, 255), (0, 1, 74), range(2), (0, 0x88880001))],
     fakes={"sub_14043AB58": lambda mu: None}, observe={"sub_14043AB58": ""})

COMMANDS = [(0, b""), (1, b"+attack"), (9, b"+Breath_Sprint"), (44, b"-MOVEright"),
            (74, b"-talk"), (90, b"skip"), (0, b"+no_such_command")]
case("Key_GetBindingForCmd", [[cmd + b"\0"] for _, cmd in COMMANDS], "int")


def assignment(binding, cmd, keys, internal):
    def setup(w):
        for k in keys:
            w.u32(KEYS + k * 12 + 8, binding)
    return {"args": [0, cmd + b"\0", b"\xCA" * 12] + ([1] if internal else []), "setup": setup}


for internal in (False, True):
    case("Key_GetCommandAssignment" + ("Internal" if internal else ""),
         [assignment(binding, cmd, keys, internal) for binding, cmd in COMMANDS
          for keys in [(), (255,), (255, 0), (11, 42, 7)]], "int")


def release(internal, catchers, started, held):
    def setup(w):
        w.u32(CATCHERS, catchers)
        w.u32(UI_STARTED, started)
        w.u8(CG_INIT, started)
        w.u32(PLAYER + 0x120, 5)
        w.u32(PLAYER + 0xD24, 2)
        for k, binding in [(0, 0), (5, 1), (6, 2), (18, 73), (19, 75), (255, 71)]:
            w.write(KEYS + k * 12, struct.pack("<iii", held, 3, binding))
    return {"args": [0, 1] if internal else [0], "setup": setup}


callbacks = {"sub_1400A4530": "i", "CL_Demo_HandleInput": "iii", "CL_ExecBinding": "iii", "UI_KeyEvent": "iii"}
for internal in (False, True):
    case("Key_ClearStates" + ("_Internal" if internal else ""),
         [release(internal, catchers, started, held) for catchers, started, held in
          [(0, 0, 0), (0, 0, 1), (1, 1, 1), (16, 1, 1), (17, 0, 1), (17, 1, 1)]],
         fakes={name: lambda mu: 0 for name in callbacks}, observe=callbacks)
case("Key_Shutdown", [{"args": [], "setup": lambda w: w.write(KEYS, b"\xCC" * (256 * 12))}])
