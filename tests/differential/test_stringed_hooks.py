"""Store stringed/stringed_hooks.cpp. Use the real code pages and language table.
Observe both outputs from the decoder, pointer advances, registration and asset lookups.
"""
import struct

from unicorn import x86_const as X

from harness import SCRATCH, _crt_cstr

CASES = []
LANG = SCRATCH + 0x1000
TRANSLATE = SCRATCH + 0x1040
FORCE = SCRATCH + 0x1080
TEXT = SCRATCH + 0x2000
ENTRY = SCRATCH + 0x3000
OUT = b"\xcc" * 4


def case(name, ret, inputs, **kwargs):
    CASES.append(dict(name=name, ret=ret, inputs=list(inputs), builds=["iw5mp_ship"], **kwargs))


def localized(language, args, text=b""):
    def setup(w):
        w.ptr(0x14881D678, LANG)
        w.u32(LANG + 16, language)
        w.u32(0x14881D6B0, int(8 <= language <= 12))
        w.write(TEXT, text + b"\0\0")
    return {"args": args, "setup": setup}


def selected(index, installed):
    def setup(w):
        for i in range(15):
            w.u32(0x140569108 + i * 16, int(i in installed))
    return {"args": [index], "setup": setup}


def init(default, current):
    def setup(w):
        w.u32(0x14881D690, default)
        w.u32(LANG + 16, current)
        w.u32(0x14881D6B0, 0xEEEEEEEE)
    return {"args": [], "setup": setup}


def registration(mu):
    return TRANSLATE if mu.reg_read(X.UC_X86_REG_RDX) & 0xFF else FORCE


case("SEH_InitLanguage", "void", (init(i % 3, i) for i in range(15)),
     fakes={"Dvar_RegisterInt": lambda mu: LANG, "Dvar_RegisterBool": registration},
     observe={"Dvar_RegisterInt": "siiiis", "Dvar_RegisterBool": "sbis"})
indices = [-1, *range(16), 0x7FFFFFFF, -0x80000000]
case("SEH_GetCurrentLanguage", "int", (localized(i, []) for i in indices))
case("SEH_GetLanguageName", "uint64", ([i] for i in indices))
case("sub_1402CA3B0", "uint64", (localized(i, []) for i in indices))
case("SEH_VerifyLanguageSelection", "int",
     (selected(i, available) for i in range(15) for available in ((), (0,), (14,), (2, 7, 9), range(15))))
case("SEH_GetLanguageIndexForName", "int",
     ([s + b"\0", OUT] for s in (b"", b"English", b"FRENCH", b"japanese", b"thai", b"leet", b"CzEcH", b"ru", b"unknown")))
case("sub_1402CA3E0", "int",
     ([s + b"\0", OUT] for s in (b"", b"e", b"EN", b"en-US", b"fr_CA", b"de", b"IT", b"es-ES", b"pt", b"ja-JP")))


def lookup(state, text, found):
    def setup(w):
        w.ptr(0x14881D688, TRANSLATE if state is not None else 0)
        w.u8(TRANSLATE + 16, state or 0)
        w.ptr(ENTRY, TEXT if found == 2 else 0)
        w.u8(ENTRY + 16, int(found != 0))
        w.write(TEXT, b"translated\0")
        w.write(0x14881D6C0, b"\xcd" * 1024)
    return {"args": [text + b"\0"], "setup": setup}


for name in ("SEH_StringEd_GetString", "SEH_SafeTranslateString"):
    case(name, "uint64",
         (lookup(state, text, found) for state in (None, 0, 1) for text in (b"", b"A", b"UI_YES", b"m" * 1025)
          for found in (0, 1, 2)),
         fakes={"DB_FindXAssetHeader": lambda mu: ENTRY if mu.mem_read(ENTRY + 16, 1)[0] else 0},
         observe={"DB_FindXAssetHeader": "isi"})


# Explicit lead and trail cutoffs, punctuation bounds and code-page gaps.
pairs = {
    0: [i << 8 for i in range(128)] + [0xFFFF],
    8: [0xAFA1, 0xB0A0, 0xB0A1, 0xC8FE, 0xC9FE, 0xB0FF],
    9: [0xA03F, 0xA13F, 0xA140, 0xA153, 0xA154, 0xA17E, 0xA17F, 0xA1A0, 0xC6A1, 0xC7A1, 0xC8FE,
        0xC940, 0xF9FE, 0xF9FF, 0xFA40],
    10: [0x8040, 0x813F, 0x8140, 0x8151, 0x8152, 0x817E, 0x817F, 0x8180, 0x9FFC, 0x9FFD, 0xA040,
         0xDF40, 0xE040, 0xEFFC, 0xF040],
    11: [0x8041, 0x8140, 0x8141, 0x814D, 0x814E, 0xFEFE, 0xFEFF, 0xFF41],
    12: [0x8140, 0xA140, 0xB0A1, 0x0041],
}
case("SEH_DecodeLetter", "uint",
     (localized(lang, [(pair >> 8) - 256, (pair & 255) - 256, OUT, punct])
      for lang, codes in pairs.items() for pair in codes for punct in (0, OUT)))


def readchar(lang, text, mode=None, punctuation=OUT):
    args = [struct.pack("<Q", TEXT), punctuation]
    if mode is not None:
        args.append(mode)
    return localized(lang, args, text)


case("SEH_ReadCharFromString", "uint",
     (readchar(lang, pair.to_bytes(2, "big")) for lang, codes in pairs.items() for pair in codes))
case("SEH_ReadCharFromStringModCase", "uint",
     [readchar(lang, bytes([byte]), mode) for lang in (0, 1, 6, 7) for mode in (1, 2)
      for byte in (0, 32, 33, 65, 90, 97, 122, 127, *range(128, 256))] +
     [readchar(lang, text, mode, 0) for lang in (0, 8, 9, 10, 11, 12) for text in (b"a", b"Z", b"\x81@", b"\xb0\xa1")
      for mode in (-1, 0, 1, 2, 3)])
case("SEH_PrintStrlen", "int",
     [localized(0, [0])] + [localized(lang, [s + b"\0"]) for lang in pairs
                             for s in (b"", b"^1A^:b^;^<", b"a\r\nb", b"^^abc^", b"\xb0\xa1\x81@\xa1@",
                                       b"\x81^1x", b"\x81", b"\x81@^;\xa1\xfe")])
case("sub_1402CA370", "int",
     ([s + bytes(4), OUT] for s in (b"a", b"\x80", b"\xc0\x80", b"\xc3\xa9", b"\xe2\x82\xac",
                                    b"\xed\xa0\x80", b"\xf0\x9f\x98\x81", b"\xff")))


# SEH_LocalizeTextMessage clears its next 1024-byte output slot. The harness
# compares the complete write journal, including final bytes after substitution.
def message_setup(index, enabled):
    def setup(w):
        w.u32(0x14881DAC0, index)
        w.write(0x14881DAD0 + ((index + 1) % 10) * 1024, b"\xcc" * 1024)
        w.ptr(0x14881D688, TRANSLATE)
        w.u8(TRANSLATE + 16, enabled)
        for i, value in enumerate((b"hello &&1!", b"&&2/&&1", b"word", b"")):
            w.ptr(ENTRY + i * 16, w.cstr(value))
    return setup


def translate_asset(mu):
    key = _crt_cstr(mu, mu.reg_read(X.UC_X86_REG_RDX))
    return {b"HELLO": ENTRY, b"SWAP": ENTRY + 16, b"WORD": ENTRY + 32, b"EMPTY": ENTRY + 48}.get(key, 0)


def digit(machine, mu):
    mu.reg_write(X.UC_X86_REG_RAX, int(48 <= (mu.reg_read(X.UC_X86_REG_RCX) & 0xFFFFFFFF) <= 57))


MESSAGES = [
    b"", b"A", b"WORD", b"MISSING", b"EMPTY", b"HELLO\x15reader", b"HELLO\x14WORD", b"HELLO\x14MISSING",
    b"SWAP\x15left\x15right", b"\x15raw\x14WORD", b"\x15&&1, &&1\x15first\x15second",
    b"\x15&&2\x15left\x15right", b"\x15&&0\x15x", b"\x15&&x\x15test", b"\x15\x16&&1\x15tail",
    b"\x15a\x16&&2\x14WORD", b"\x14\x15\x14WORD\x15", b"HELLO\x15\x16&&1", b"\x15a\x15&&1",
    b"\x15" + b"x" * 1023,
]
case("SEH_LocalizeTextMessage", "uint64",
     ({"args": [msg + b"\0", b"test\0", err], "setup": message_setup(i % 10, enabled)}
      for i, msg in enumerate(MESSAGES) for enabled in (0, 1) for err in (0, 1)),
     fakes={"DB_FindXAssetHeader": translate_asset,
            "va": lambda mu: mu.reg_read(X.UC_X86_REG_RDX)},
     observe={"DB_FindXAssetHeader": "isi", "va": "ss"},
     imports={"api-ms-win-crt-string-l1-1-0.dll!isdigit": (digit, 0)})
