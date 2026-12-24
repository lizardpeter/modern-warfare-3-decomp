"""P0053 (B0054): the player's name is a setting.

- PlayerName_Get gives the setting cleaned: 15 characters, no character that ends or splits what a name is put into, and
  "Unknown Soldier" when nothing is left.
- PlayerName_Frame writes it into a signed-in player's record and leaves a record without a user alone.
"""
import struct

from test_mouse import dll_static

BUILDS = ["iw5mp_ship"]
PATCH = "P0053"
USER, GAMERTAG = 0, 0x201DE4  # GdkPlayerRecord
NAMES = [
    ("lizardpeter", "lizardpeter"), ("", "Unknown Soldier"), ("   ", "Unknown Soldier"), ("  a b  ", "a b"),
    ("a\\b\"c;d%s", "abcds"), ("0123456789abcdefgh", "0123456789abcde"), ("\\\\;;%%\"", "Unknown Soldier"),
    ("caf\xe9\x01\x7f!", "caf!"), ("fourteen chars x", "fourteen chars"),
]


def setting(w, text):
    w.ptr(dll_static("s_name"), w.alloc(bytes(0x10) + struct.pack("<Q", w.cstr(text)) + bytes(0x40)))


def check_clean(ctx):
    for text, expected in NAMES:
        r = ctx.m.call(ctx.enhanced("PlayerName_Get"), [], "cstr", lambda w: setting(w, text))
        got = r[0].decode() if isinstance(r[0], bytes) else r[0]
        assert got == expected, f"{text!r}: {got!r}, not {expected!r}"


def check_record(ctx):
    records = record_address()
    for signed_in in (False, True):
        def setup(w):
            setting(w, "lizardpeter")
            w.ptr(records + USER, 0x1234 if signed_in else 0)
            w.write(records + GAMERTAG, bytes(16))
        r = ctx.m.call(ctx.enhanced("PlayerName_Frame"), [], "void", setup)
        assert not isinstance(r[0], str), r[0]
        text = bytes(r[2].get(records + GAMERTAG + i, b"\0")[0] for i in range(16))
        assert text == (b"lizardpeter".ljust(16, b"\0") if signed_in else bytes(16)), (signed_in, text)


def record_address():
    import symbols
    return next(va for s, (va, kind) in symbols.table("iw5mp_ship").items() if "s_gdkPlayerRecords" in s)


CHECKS = [check_clean, check_record]
