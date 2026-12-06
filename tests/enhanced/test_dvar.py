"""P0023 (B0011, B0012): the field of view unlocked and archived; r_vsync off and cg_fovScale 1.6 by default."""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "differential"))
import test_dvar as td  # noqa: E402
from harness import TLS_BLOCK, TLS_SIZE  # noqa: E402

PATCH = "P0023"
BUILDS = ["iw5mp_ship"]
CHEAT, ARCHIVE = 0x4, 0x1


def expected(kind, name, flags, value):
    """The flags and value the enhanced registration passes on, from the original's."""
    n = name.rstrip(b"\0").lower()
    if kind == "float" and n in (b"cg_fov", b"cg_fovscale"):
        flags = (flags & ~CHEAT) | ARCHIVE
    if kind == "bool" and n == b"r_vsync":
        value = struct.pack("<I", 0)
    if kind == "float" and n == b"cg_fovscale":
        value = struct.pack("<f", 1.6)
    return flags, value


def run(ctx, entry, inp, ret):
    names = {a: n for n in td.OBSERVE for a in ctx.hooks({n: 0})}
    r = ctx.m.call(entry, inp["args"], ret, setup=inp["setup"], fakes=ctx.hooks(td.FAKES),
                   observe=ctx.hooks(td.OBSERVE))
    assert not isinstance(r[0], str), r[0]
    calls = [(names[c[0]], *c[1:]) for c in r[3]]
    tls = {a: v for a, v in r[2].items() if TLS_BLOCK <= a < TLS_BLOCK + TLS_SIZE}
    return r[0], calls, tls, {a: v for a, v in r[2].items() if a not in tls}


def check(ctx, name, kind, inputs):
    from test_online import installed_redirect
    entry = ctx.original(name)
    changed = 0
    for inp in inputs:
        want = run(ctx, entry, inp, "uint64")
        with installed_redirect(ctx, entry):
            got = run(ctx, entry, inp, "uint64")
        assert got[0] == want[0] and got[3] == want[3], (inp["args"][0], got, want)
        assert len(got[1]) == len(want[1]), (got[1], want[1])
        for g, w in zip(got[1], want[1]):
            if w[0] == "Dvar_FindMalleableVar":
                assert g == w, (g, w)
                continue
            # Dvar_RegisterNew (name, type, flags, value, domain, desc) / Dvar_Reregister (dvar first)
            k = 1 if w[0] == "Dvar_Reregister" else 0
            flags, value = expected(kind, w[1 + k], w[3 + k], w[4 + k])
            assert g[:3 + k] == w[:3 + k] and g[5 + k:] == w[5 + k:], (g, w)
            assert (g[3 + k], g[4 + k]) == (flags, value), (inp["args"][0], g, (flags, value))
            changed += (flags, value) != (w[3 + k], w[4 + k])
            # the thread's modified flags (+0x28 of the TLS block, zero before the call) take the passed flags
            word = bytes(got[2].get(TLS_BLOCK + 0x28 + i, b"\0")[0] for i in range(4))
            assert struct.unpack("<I", word)[0] == flags, (inp["args"][0], word.hex(), flags)
    assert changed, f"{name}: no input exercised a rule"


def check_bool_registrations(ctx):
    """r_vsync (any case) registers false; every other bool, and the flags, are the original's."""
    check(ctx, "Dvar_RegisterBool", "bool", td.bool_inputs())


def check_float_registrations(ctx):
    """cg_fov and cg_fovScale (any case) register without DVAR_CHEAT and archived, cg_fovScale at 1.6; near misses
    (cg_fovScaleX) and other floats are the original's."""
    check(ctx, "Dvar_RegisterFloat", "float", td.float_inputs())


CHECKS = [check_bool_registrations, check_float_registrations]
