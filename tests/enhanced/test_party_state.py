"""P0038 (B0032): a host's party state part outside the 7 is dropped.

- Part 7 (the most 3 bits give): the original writes past the 0x24B0-byte structure (into the guard bytes after it);
  the enhanced build writes nothing at all, for every message size.
- Parts 0..6: the differential test's 49 inputs give the same structure as the original.
"""
import test_partyclient as T

BUILDS = ["iw5mp_ship"]
PATCH = "P0038"
FAKES = {"MSG_ReadLong": T.read_long, "MSG_ReadBits": T.read_bits}


def run(ctx, fn, inp):
    a = inp["args"]
    r = ctx.m.call(fn, [bytearray(a[0]), a[1]], "void", inp["setup"], ctx.hooks(FAKES), {})
    assert not isinstance(r[0], str), r[0]
    return r


def check_part_seven_dropped(ctx):
    for cursize in (0, 100, 0x4EE, 0x700):
        inp = T.case(7, 3, 1234, cursize, 99 + cursize)
        before = bytes(inp["args"][0])
        want = run(ctx, ctx.original("PartyClient_PreParsePartyState"), inp)
        assert want[1][0][T.STATE_SIZE:] != T.GUARD or cursize == 0, "the original stays inside"
        got = run(ctx, ctx.enhanced("PartyClient_PreParsePartyState"), inp)
        assert got[1][0] == before, cursize


def check_valid_parts_unchanged(ctx):
    for i, inp in enumerate(T.inputs()):
        want = run(ctx, ctx.original("PartyClient_PreParsePartyState"), inp)
        got = run(ctx, ctx.enhanced("PartyClient_PreParsePartyState"), inp)
        assert got[1] == want[1], f"input {i}"


CHECKS = [check_part_seven_dropped, check_valid_parts_unchanged]

