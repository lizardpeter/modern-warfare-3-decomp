"""Store dvar conversion and setters. Keep the real enum search, parser and bounded
copies in the path. Model only the CRT scans, formatting and final mutation.
"""
import struct

from unicorn import x86_const as X

from harness import OBJECTS, _crt_args, _crt_cstr, _set_xmm_double

DVAR = OBJECTS + 0x100
TABLE = OBJECTS + 0x300
TEMP = OBJECTS + 0x500
NEW = OBJECTS + 0x700
VARNAME = b"r_settings\0"
MISSING = b"absent\0"
LABELS = (b"alpha", b"beta", b"1", b"99fps")
SOURCES = (0, 1, 2, 3)
COLORS = ((0., -0., 1., 2.), (0.5, -1., 0.4995 / 255., 0.5 / 255.), (float("nan"), 0.1, 0.9, 1.))
CONVERSIONS = {
    0: (b"0", b"-1", b"truth"),
    1: (b"-0", b"-3.5", b"1e-7"),
    2: (b"1 2", b"2.75", b""),
    3: (b"1 2 3", b"( 5, 6, -7 )", b"4 2", b"no numbers"),
    4: (b"1 2 3 4", b"1 2"),
    5: (b"0", b"-2147483648", b" +4tail"),
    6: (b"AlPHA", b"bet", b"beta", b"1", b"01", b"99", b"missing", b"4294967297", b""),
    7: (b"", b"name with spaces", b"x" * 1023, b"y" * 1200),
    8: (b"-1 .5 1 2", b"1 0.3", b""),
    9: (b"( 1, 0.5, 0 )", b"1 2 3"),
}


def setup(kind, labels=LABELS):
    def initialize(w):
        w.write(DVAR, bytes(range(96)))
        w.u8(DVAR + 12, kind)
        w.u32(DVAR + 48, 3)
        w.u32(DVAR + 64, len(labels))
        w.ptr(DVAR + 72, TABLE)
        for i, s in enumerate(labels):
            w.ptr(TABLE + i * 8, w.cstr(s))
    return initialize


def input_for(kind, *args):
    return {"args": list(args), "setup": setup(kind)}


def real64(mu):
    _set_xmm_double(mu, float(_crt_cstr(mu, _crt_args(mu, 1)[0])))


def stack_args(mu, count):
    sp = mu.reg_read(X.UC_X86_REG_RSP)
    return struct.unpack("<" + "Q" * count, mu.mem_read(sp + 40, count * 8))


def scan(mu):
    string, fmt, a, b = _crt_args(mu, 4)
    text, fmt = _crt_cstr(mu, string), _crt_cstr(mu, fmt)
    assert fmt in (b"%g %g", b"%g %g %g", b"( %g, %g, %g )", b"%g %g %g %g")
    if fmt.startswith(b"("):
        if not text.startswith(b"("):
            return 0
        tokens = text.strip(b"()").split(b",")
    else:
        tokens = text.split()
    written = 0
    for dst, token in zip([a, b, *stack_args(mu, fmt.count(b"%g") - 2)], tokens):
        try:
            number = float(token)
        except ValueError:
            break
        mu.mem_write(dst, struct.pack("<f", number))
        written += 1
    return written


def format_bytes(fmt, first, rest=()):
    if fmt == b"%i":
        return str(struct.unpack("<i", struct.pack("<I", first & 0xffffffff))[0]).encode()
    assert fmt in (b"%g", b"%g %g %g", b"%g %g %g %g")
    return fmt % tuple(struct.unpack("<d", struct.pack("<Q", v))[0] for v in (first, *rest))


def sprintf(mu):
    dst, size, fmt, arg = _crt_args(mu, 4)
    fmt = _crt_cstr(mu, fmt)
    text = format_bytes(fmt, arg, stack_args(mu, max(0, fmt.count(b"%g") - 1)))
    mu.mem_write(dst, text[:size - 1] + b"\0")
    return len(text)


def va(mu):
    fmt, arg = _crt_args(mu, 2)
    mu.mem_write(TEMP, format_bytes(_crt_cstr(mu, fmt), arg) + b"\0")
    return TEMP


def pointed_string(mu, raw):
    return _crt_cstr(mu, struct.unpack("<Q", mu.mem_read(raw, 8))[0])


def active_value(mu, raw):
    kind = mu.mem_read(DVAR + 12, 1)[0]
    if kind == 7:
        return pointed_string(mu, raw)
    return bytes(mu.mem_read(raw, {0: 1, 2: 8, 3: 12, 4: 16, 9: 12}.get(kind, 4)))


def case(name, inputs, ret="void"):
    calls = {"Dvar_FindMalleableVar": "s", "Dvar_RegisterNew": ("s", "b", "i", pointed_string, "v", "s"),
             "Dvar_SetVariant": ("q", active_value, "i"), "Com_sprintf": "xis", "va": "sq", "sscanf": "ss"}
    fakes = {"Dvar_FindMalleableVar": lambda mu: 0 if _crt_cstr(mu, _crt_args(mu, 1)[0]) == MISSING[:-1] else DVAR,
             "Dvar_RegisterNew": lambda mu: NEW, "Dvar_SetVariant": lambda mu: 0,
             "Com_sprintf": sprintf, "va": va, "sscanf": scan, "api-ms-win-crt-convert-l1-1-0.dll!atof": real64}
    return {"name": "Dvar_" + name, "ret": ret, "builds": ["iw5mp_ship"], "inputs": inputs,
            "fakes": fakes, "observe": calls}


def converted(target, with_source):
    return [input_for(kind, target, string + b"\0", *src) for kind, strings in CONVERSIONS.items()
            for string in strings for src in ([(s,) for s in SOURCES] if with_source else [()])]


# Win64 returns a 16-byte union in caller-supplied storage. Poison unused
# bytes to detect wider writes than the Store performs, including partial scans.
CASES = [
    case("StringToValue", [input_for(kind, b"\xd3" * 24, kind, DVAR + 64, s + b"\0")
                           for kind, strings in {**CONVERSIONS, 255: (b"unused",)}.items() for s in strings], "uint64"),
    case("StringToColor", [[s + b"\0", b"\xa5" * 16] for s in
                            (b"0 1 0.5 0.25", b"-0.2 1.3", b"1", b"invalid", b"", b"nan inf -inf 0")]),
    case("StringToEnum", [{"args": [DVAR + 64, s + b"\0"], "setup": setup(6, labels)}
                          for labels in ((), LABELS, (b"x", b"X", b"9a", b"9b"))
                          for s in (*CONVERSIONS[6], b"x", b"9", b"9a", b"+1", b"-1", b" 1", b"2147483648")], "int"),
    case("SetFromString", converted(DVAR, False)),
    case("SetFromStringFromSource", converted(DVAR, True)),
    case("SetFromStringByName", converted(VARNAME, False) + [input_for(7, MISSING, b"new\0")]),
    case("SetFromStringByNameFromSource", converted(VARNAME, True) +
         [input_for(7, MISSING, b"new\0", s) for s in SOURCES], "uint64"),
    case("SetVec3", [input_for(t, DVAR, *(("f", n) for n in vals[:3])) for t in (3, 9, 7) for vals in COLORS]),
    case("SetColor", [input_for(t, DVAR, *(("f", n) for n in vals)) for t in (8, 7) for vals in COLORS]),
]

for suffix, kinds, values in [("Bool", (0, 7), [0, 1]),
                              ("Int", (5, 6, 7), [-2**31, -1, 0, 1, 2**31 - 1]),
                              ("Float", (1, 7), [("f", n) for n in (-0., 0.5, 1324.5, float("inf"))]),
                              ("String", (7, 6), [s + b"\0" for s in CONVERSIONS[7] + CONVERSIONS[6]])]:
    CASES.append(case("Set" + suffix, [input_for(t, DVAR, v) for t in kinds for v in values]))
    CASES.append(case("Set" + suffix + "ByName", [input_for(t, VARNAME, v) for t in kinds for v in values] +
                      [input_for(7, MISSING, v) for v in values]))
    if suffix != "String":
        CASES.append(case("Set" + suffix + "FromSource",
                          [input_for(t, DVAR, v, s) for t in kinds for v in values for s in SOURCES]))
