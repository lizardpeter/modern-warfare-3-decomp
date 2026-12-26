"""Store loaded menu array and 16-entry open stack. The two counts are independent."""
from itertools import product
import struct

from harness import SCRATCH

DC = 0x14890FF80
CLIENT_UI = 0x140E1EB90


def menu(index):
    return SCRATCH + index * 0x200


def context(order, loaded=4):
    buf = bytearray(0x14D0)
    struct.pack_into("<i", buf, 0x20, 7)
    for i in range(loaded):
        struct.pack_into("<Q", buf, 0x38 + 8 * i, menu(i))
    struct.pack_into("<I", buf, 0x1438, loaded)
    for i, index in enumerate(order):
        struct.pack_into("<Q", buf, 0x1440 + 8 * i, menu(index))
    struct.pack_into("<i", buf, 0x14C0, len(order))
    return bytes(buf)


def populate(order, flags, full, global_context=False):
    def setup(w):
        for i, name in enumerate([b"settings", b"map", b"SETTINGS", b"pause"]):
            record = bytearray(0x200)
            struct.pack_into("<QQ", record, 0, menu(i) + 0x100, menu(i) + 0x180)
            struct.pack_into("<I", record, 0x58, flags[i])
            struct.pack_into("<i", record, 0x100, full[i])
            record[0x180:0x180 + len(name)] = name
            w.alloc(record)
        if global_context:
            w.u32(DC, 0)
            w.u32(DC + 0x14C0, len(order))
            for i, index in enumerate(order):
                w.ptr(DC + 0x1440 + 8 * i, menu(index))
    return setup


STACKS = [[], [2], [1, 0, 3], [0, 1, 2, 1, 3], [3, 2, 1, 0] * 4]


def visible(global_context=False):
    for order, flags, full in product(STACKS, [(0, 2, 0, 2), (2, 4, 6, 4), (6, 6, 0, 0), (0, 2, 4, 0x86)],
                                      [(0, 0, 0, 0), (1, 0, 1, 0), (0, -1, 0, 2)]):
        yield dict(args=[0] if global_context else [context(order)],
                   setup=populate(order, flags, full, global_context))


def lookup():
    for loaded, name in product([0, 1, 2, 4], [b"settings", b"Map", b"PaUse", b"setting", b""]):
        yield dict(args=[context([], loaded), name + b"\0"], setup=populate([], [0] * 4, [0] * 4))


def case(name, inputs, ret="int", **kwargs):
    return dict(name=name, ret=ret, inputs=list(inputs), builds=["iw5mp_ship"], **kwargs)


CASES = [
    case("Menu_Setup", [[context(order)] for order in STACKS], "void", observe={"sub_14001DC20": "q"}),
    case("Menu_Count", [[context([1], count)] for count in [0, 1, 2, 16, 320, 640]]),
    case("Menus_FindByName", lookup(), "uint64", observe={"I_stricmp": "ss"}),
    case("Menu_GetFocused", visible(), "uint64"),
    case("Menu_GetTopOfStack", [[context(order), offset] for order, offset in product(STACKS, range(18))], "uint64"),
    case("Menus_AnyFullScreenVisible", visible()),
    case("UI_IsFullscreen", visible(True), observe={"Menus_AnyFullScreenVisible": "q"}),
    case("CL_AnyLocalClientStateActive", [dict(args=[], setup=lambda w, s=s: w.u32(CLIENT_UI + 0x5C, s))
                                         for s in [-1, 0, 1, 5, 7, 8, 9, 10]], "bool"),
]
for name in ["Menus_RemoveFromOpenStack", "Menus_MenuIsInStack"]:
    CASES.append(case(name, [[context(order), menu(index)] for order, index in product(STACKS, range(5))]))
