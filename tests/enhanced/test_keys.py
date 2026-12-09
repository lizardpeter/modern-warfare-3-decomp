"""P0029 (B0022): a single character from 0x80 up isn't a key.

On the differential test's 394 inputs (every byte, hex forms, names, random strings) the enhanced Key_StringToKeynum
returns what the original does, except a single byte from 0x80 up: the original's sign-extended -128..-1, here -1.
"""
import test_cl_keys

BUILDS = ["iw5mp_ship"]
PATCH = "P0029"


def check_high_bytes_are_no_key(ctx):
    changed = 0
    for inp in test_cl_keys.inputs():
        args, setup = inp["args"], inp.get("setup")
        want = ctx.m.call(ctx.original("Key_StringToKeynum"), args, "int", setup, {}, {})[0]
        got = ctx.m.call(ctx.enhanced("Key_StringToKeynum"), args, "int", setup, {}, {})[0]
        assert not isinstance(got, str), got
        if want < 0 and want != -1:
            assert got == -1, (want, got)
            changed += 1
        else:
            assert got == want, (args, want, got)
    assert changed == 127, changed  # 0x80..0xFE; 0xFF is -1 in both


CHECKS = [check_high_bytes_are_no_key]
