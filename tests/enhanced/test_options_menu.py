"""P0054 (B0055): the enhanced options page's sensitivity field.

The page itself is made from the game's own menus and is checked by playing. Its sensitivity is typed into a text setting,
and OptionsMenu_Frame gives m_sens what the text says: once for each change, within m_sens's range, and nothing for a text
that is empty or unfinished.
"""
import re
import struct

from unicorn import x86_const as x86

from test_mouse import dll_static

BUILDS = ["iw5mp_ship"]
PATCH = "P0054"


def atof(m, mu):
    text = bytes(mu.mem_read(mu.reg_read(x86.UC_X86_REG_RCX), 16)).split(b"\0")[0].decode()
    number = re.match(r"-?\d*\.?\d*", text).group()
    value = float(number) if re.search(r"\d", number) else 0.0
    mu.reg_write(x86.UC_X86_REG_XMM0, struct.unpack("<Q", struct.pack("<d", value))[0])
    return 0


def frame(ctx, text, taken=""):
    ctx.imports({"api-ms-win-crt-convert-l1-1-0.dll!atof": (atof, 0)})
    def setup(w):
        w.ptr(dll_static("s_sensitivityText"), w.alloc(bytes(0x10) + struct.pack("<Q", w.cstr(text)) + bytes(0x40)))
        w.write(dll_static("s_sensitivityTaken"), taken.encode() + b"\0")
    fakes = ctx.hooks({"Dvar_SetFloat": lambda mu: 0})
    observe = ctx.hooks({"Dvar_SetFloat": "pf"})
    r = ctx.m.call(ctx.enhanced("OptionsMenu_Frame"), [], "void", setup, fakes, observe)
    assert not isinstance(r[0], str), r[0]
    return [round(struct.unpack("<f", struct.pack("<I", c[2]))[0], 4) for c in r[3]]


def check_sensitivity_text(ctx):
    for text, expected in (("2.35", [2.35]), ("2.", [2.0]), ("2", [2.0]), ("0.01", [0.01]), ("100", [100.0]), ("", []), (".", []),
                           ("0", []), ("0.", []), ("250", []), ("-3", []), ("x", [])):
        assert frame(ctx, text) == expected, (text, frame(ctx, text))
    assert frame(ctx, "2.35", "2.35") == [], "set again though the text didn't change"


CHECKS = [check_sensitivity_text]
