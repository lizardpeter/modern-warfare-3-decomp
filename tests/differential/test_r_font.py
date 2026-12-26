"""Store gfx_d3d/r_font.cpp. Synthetic fonts have distinct advances including
unsigned values above 127. Compare pointers into the glyph array and the source
text, so a different wrap location cannot pass by returning an identical suffix.
"""
import random
import struct

from unicorn import x86_const as X

from harness import SCRATCH

CASES = []
LANG = SCRATCH + 0x100
GLYPHS = SCRATCH + 0x1000
LETTERS = [*range(32, 128), 128, 0xA1, 0xC1, 0xE1, 0xFF, 0x8140, 0x8152, 0xA140, 0xB0A1, 0xFFFF]
GLYPH_DATA = b"".join(struct.pack("<HbbBBBxffff", c, 1, -2, (i * 17 + 3) % 256, 8, 12, 0, 0, 1, 1)
                      for i, c in enumerate(LETTERS))
rng = random.Random(0x1D9CF0)


def case(name, ret, inputs, **kwargs):
    CASES.append(dict(name=name, ret=ret, inputs=list(inputs), builds=["iw5mp_ship"], **kwargs))


def font(height=48, count=len(LETTERS)):
    return struct.pack("<QiiQQQ", 0, height, count, 0, 0, GLYPHS)


def sample(args, language=0):
    def setup(w):
        w.ptr(0x14881D678, LANG)
        w.u32(LANG + 16, language)
        w.u32(0x14881D6B0, int(8 <= language <= 12))
        w.write(GLYPHS, GLYPH_DATA)
    return {"setup": setup, "args": args}


case("R_GetCharacterGlyph", "uint64",
     (sample([font(count=n), c]) for n in (96, 97, len(LETTERS))
      for c in [0, 31, *LETTERS, 129, 0xB0A2, 0x10000, 0xFFFFFFFF]))
case("R_TextHeight", "int", ([font(height)] for height in (-32, 0, 1, 48, 72, 0x7FFFFFFF)))
case("R_NormalizedTextScale", "float",
     ([font(height), ("f", scale)] for height in (-1, 0, 1, 15, 24, 48, 64, 0x7FFFFFFF)
      for scale in (-0.0, 0.0, 0.1, -0.7, 1.0, 12345.678, 1e-40, 1e38, float("inf"), float("nan"))))
case("R_FontGetRandomLetter", "uint",
     ([0, seed] for seed in [0, 1, -1, 0x7FFFFFFF, -0x80000000, *(rng.getrandbits(32) for _ in range(128))]))
case("R_RegisterFont", "uint64",
     ([s + b"\0", track] for s in (b"", b"fonts/default", b"Font_X") for track in (-1, 0, 1, 10)),
     fakes={"DB_FindXAssetHeader": lambda mu: 0x123456789}, observe={"DB_FindXAssetHeader": "isi"})


def utf8_inputs():
    for c in (0, 1, 127, 128, 0x7FF, 0x800, 0xD7FF, 0xD800, 0xDFFF, 0xE000, 0xFFFF, 0x10000,
              0x10FFFE, 0x10FFFF):
        yield chr(c).encode("utf-8", "surrogatepass")
    for lead in range(256):
        yield bytes([lead]) + rng.randbytes(3)
    yield from (b"\xc0\x80", b"\xc1\xbf", b"\xc3\x7f", b"\xe0\x80\x80", b"\xed\xa0\x80", b"\xf0\x80\x80\x80")


case("GetGlyphFromUTF8", "int", ([s + bytes(4), b"\xcc" * 4] for s in utf8_inputs()))
names = ["", " ._", "Player", "łódź", "Привет", "日本人", "aあ", "Київ", "École", "🐟", "A🐟Z"]
case("MakeUTF8NameSafeForAllLanguages", "bool",
     (sample([(s + bytes(4)).ljust(35, b"\xcc"), limit], lang) for lang in (0, 6, 7, 10)
      for s in [*(n.encode() for n in names), b"A\xffZ", b"\xff", b"\xc0\xaf"] for limit in (1, 2, 3, 9, 32)))

STRINGS = [b"", b"aZ", b"^0x^;Y^<", b"^^1", b"^", b"\r\nx", b"abc\rN", b"one\ttwo", b"two words",
           b"\xb0\xa1a\x81@", b"\x81^1ab", b"\xa1@\xe1", b"\xff%c", b"abc\nd", b"ab  c"]
case("R_TextWidth", "int",
     (sample([s + b"\0", limit, font()], lang) for lang in (0, 10) for s in STRINGS for limit in (-1, 0, 1, 2, 20)))
case("R_TextWidthModCase", "int",
     (sample([s + b"\0", limit, font(), mode], lang) for lang in (0, 6, 9) for s in STRINGS
      for mode in (0, 1, 2, 3) for limit in (0, 2)))


def isspace(machine, mu):
    c = mu.reg_read(X.UC_X86_REG_RCX) & 0xFFFFFFFF
    mu.reg_write(X.UC_X86_REG_RAX, int(c == 32 or 9 <= c <= 13))


ICONS = [b"^\x01\x20\x20\x03abc", b"^\x02\x80\x10\x01i", b"^\x01\x08\x10\0"]
WRAP = STRINGS + [icon + b" a" for icon in ICONS] + [b"a" + icon + b"b" for icon in ICONS]


def wrap_inputs(mod):
    for n, s in enumerate(WRAP):
        for language in (0, 10):
            for limit, width, scale in [(0, 60, 0.5), (1, 0, 0.0), (3, 10000, 1.0), (len(s), 1000, 1.0),
                                        (len(s) + 1, -1, 1.25), (-1, 20, float("nan"))]:
                for f in (font(29), 0):
                    args = [s + b"\0", limit, width, f, ("f", scale)]
                    if mod:
                        args.append(1 + (n % 2))
                    yield sample(args, language)


for mod in (False, True):
    case("R_TextLineWrapPosition" + ("ModCase" if mod else ""), "uint64", wrap_inputs(mod),
         imports={"api-ms-win-crt-string-l1-1-0.dll!isspace": (isspace, 0)})


def console_inputs():
    for language in (0, 10):
        for text in (b"", b"ab", b"^1x^;b", b"\x81@a", b"\nabc", *ICONS, b"a" + ICONS[1] + b"b"):
            for start in (0, 25, 29, 30, 31):
                ring = bytearray(32)
                for i, byte in enumerate(text):
                    ring[(start + i) & 31] = byte
                yield sample([bytes(ring), len(ring), start, len(text), font(29)], language)


case("R_ConsoleTextWidth", "int", console_inputs())
