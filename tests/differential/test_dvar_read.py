"""Dvar accessors against the Store. Keep three different 16-byte values at +10/+20/+30.
Observe the full by-value argument, not the address of the caller's stack temporary.
"""
import struct

from harness import OBJECTS, _crt_args, _crt_cstr, _set_xmm_double

DVAR = OBJECTS + 0x1000
SECOND = DVAR + 0x100
VALUE = DVAR + 0x200
ENTRIES = DVAR + 0x300
RETURN = DVAR + 0x400
NAME = b"r_test\0"
LABELS = [b"alpha", b"beta", b"gamma"]
CSTRING = "api-ms-win-crt-string-l1-1-0.dll!"
CONVERT = "api-ms-win-crt-convert-l1-1-0.dll!"


def fixture(kind, value=b"", count=3):
    def setup(w):
        w.write(DVAR, bytes(range(96)))
        w.u8(DVAR + 12, kind)
        w.write(DVAR + 16, value)
        w.u32(DVAR + 64, count)
        w.ptr(DVAR + 72, ENTRIES if count else 0)
        for i, label in enumerate(LABELS):
            w.ptr(ENTRIES + i * 8, w.cstr(label))
        w.write(RETURN, b"formatted\0")
    return setup


def named(kind, value=b"", *args, count=3):
    return {"args": [NAME, *args], "setup": fixture(kind, value, count)}


def text_input(string, *args):
    def setup(w):
        fixture(7, struct.pack("<Q", VALUE))(w)
        w.write(VALUE, string + b"\0")
    return {"args": [NAME, *args], "setup": setup}


def names(a, b):
    def setup(w):
        w.ptr(DVAR, w.cstr(a))
        w.ptr(SECOND, w.cstr(b))
    return {"args": [DVAR, SECOND], "setup": setup}


def atof(mu):
    # Exact finite decimal fixtures. The callee returns a double, which the original narrows.
    _set_xmm_double(mu, float(_crt_cstr(mu, _crt_args(mu, 1)[0])))


def parse_color(mu):
    string, dst = _crt_args(mu, 2)
    mu.mem_write(dst, bytes(map(int, _crt_cstr(mu, string).split())))
    return 0


def format_buffer(mu):
    _, _, dst, length = _crt_args(mu, 4)
    mu.mem_write(dst, b"formatted"[:length - 1] + b"\0")
    return 0


def case(name, ret, inputs, *, lookup=False, fakes=None, observe=None):
    fakes, observe = dict(fakes or {}), dict(observe or {})
    if lookup:
        fakes["Dvar_FindMalleableVar"] = lambda mu: DVAR if _crt_cstr(mu, _crt_args(mu, 1)[0]) == NAME[:-1] else 0
        observe["Dvar_FindMalleableVar"] = "s"
    return {"name": "Dvar_" + name, "ret": ret, "builds": ["iw5mp_ship"], "inputs": inputs,
            "fakes": fakes, "observe": observe}


MISSING = b"missing\0"
INTS = [named(t, struct.pack("<i", i)) for t in (5, 6) for i in (-2**31, -1, 0, 1, 2**31 - 1)]
BOOLS = [named(0, bytes([i])) for i in (0, 1)]
FLOATS = [named(1, struct.pack("<f", f)) for f in
          (0., -0., 3.75, -41.625, 2147483520., 2147483648., -2147483648., 1e30, float("inf"), float("nan"))]
STRINGS = [text_input(s) for s in (b"", b"+0", b" -15x", b"31", b"true", b"2147483648")]
ENUMS = [named(6, struct.pack("<i", i), count=n) for n, i in ((0, -1), (1, 0), (3, 1), (3, 2))]
NAMES = [b"", b"abc", b"AbC", b"a", b"ABCD", b"r_smp", b"z"]
RESULT = {"Dvar_ValueToString": lambda mu: RETURN}
FORMAT = {"Dvar_ValueToString": "qv"}
FUNCS = {CSTRING + "isdigit": lambda mu: int(48 <= _crt_args(mu, 1)[0] <= 57),
         CSTRING + "isalnum": lambda mu: int(bytes([_crt_args(mu, 1)[0] & 255]).isalnum())}
OUT = b"\xCD" * 24
COLORS = [bytes((i, 255 - i, i ^ 0x80, i ^ 0x7F)) for i in range(256)]
CASES = [
    case("CompareNames", "bool", [names(a, b) for a in NAMES for b in NAMES]),
    case("IsValidName", "bool", [[0], [b"\0"], [b"a_09_Z\0"], [b"a b\0"]] +
         [[b"x" + bytes([i]) + b"z\0"] for i in range(1, 128)], fakes=FUNCS),
    case("EnumToString", "cstr", [dict(inp, args=[DVAR]) for inp in ENUMS]),
    case("IndexStringToEnumString", "cstr", [
        {"args": [DVAR, s + b"\0"], "setup": fixture(6, count=n)}
        for n in (0, 1, 3) for s in (b"", b"0", b"1", b"02", b"3", b"-1", b"+1", b" 1", b"2x", b"9999999999")],
         fakes=FUNCS),
    case("FindVar", "uint64", [[NAME], [MISSING]], lookup=True),
    case("GetBool", "bool", [[MISSING]] + BOOLS + STRINGS, lookup=True),
    case("GetInt", "int", [[MISSING]] + INTS + STRINGS, lookup=True),
    case("GetInt64", "int64", [[MISSING]] + INTS + BOOLS + FLOATS +
         [text_input(s) for s in (b"-9223372036854775808", b"4294967300", b"9223372036854775807")],
         lookup=True, fakes={CONVERT + "_atoi64": lambda mu: int(_crt_cstr(mu, _crt_args(mu, 1)[0]))},
         observe={CONVERT + "_atoi64": "s"}),
    case("GetFloat", "float", [[MISSING]] + FLOATS + [text_input(s) for s in (b"-0", b"3.14159265", b"-123e-5")],
         lookup=True, fakes={CONVERT + "atof": atof}, observe={CONVERT + "atof": "s"}),
    case("GetString", "cstr", [[MISSING]] + ENUMS + STRINGS, lookup=True),
    case("GetUnpackedColor", "void",
         [{"args": [DVAR, OUT], "setup": fixture(8, c)} for c in COLORS] +
         [dict(text_input(b"0 125 201 255"), args=[DVAR, OUT])],
         fakes={"Dvar_StringToColor": parse_color}, observe={"Dvar_StringToColor": "s"}),
    case("GetUnpackedColorByName", "void", [[MISSING, OUT], text_input(b"1 31 201 72", OUT)] +
         [named(8, c, OUT) for c in COLORS[::17]], lookup=True,
         fakes={"Dvar_StringToColor": parse_color}, observe={"Dvar_StringToColor": "s"}),
    case("GetVariantString", "cstr", [[MISSING], named(4)], lookup=True, fakes=RESULT, observe=FORMAT),
    case("GetVariantStringWithDefault", "cstr", [[MISSING, b"default\0"], named(4, b"", b"default\0")],
         lookup=True, fakes=RESULT, observe=FORMAT),
    case("GetVariantStringToBuffer", "void", [[MISSING, OUT, 0], [MISSING, OUT, 24]] +
         [named(4, b"", OUT, n) for n in (1, 5, 24)], lookup=True,
         fakes={"Dvar_ValueToStringBuffer": format_buffer}, observe={"Dvar_ValueToStringBuffer": "qvqi"}),
    case("SetModified", "void", [[bytes(range(96))], [bytes(96)], [b"\xff" * 96]]),
    case("Reset", "void", [{"args": [DVAR, i], "setup": fixture(4)} for i in range(4)],
         fakes={"Dvar_SetVariant": lambda mu: 0}, observe={"Dvar_SetVariant": "qvi"}),
] + [case(name, "cstr", [{"args": [DVAR], "setup": fixture(4)}], fakes=RESULT, observe=FORMAT)
     for name in ("DisplayableValue", "DisplayableLatchedValue")]
