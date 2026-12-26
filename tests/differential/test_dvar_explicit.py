"""External dvars becoming typed, with aliases between the three string slots.

The numeric parser is tested separately. Supply all 16 bytes here so inactive lanes
of scalar parser results are deterministic before their full-width stores.
"""
import struct

from harness import _crt_args, _crt_cstr
import test_dvar_variant as v
from test_dvar_variant import DVAR, FIRST, SECOND, THIRD, OTHER, NEW, scalar, pointer, vector, pair, noop

PARSED = NEW + 0x100
OLD_NAME = NEW + 0x200
REGISTERED = NEW + 0x300


def parse(mu):
    dest, kind, _, text = _crt_args(mu, 4)
    value = pointer(text) if (kind & 255) == 7 else bytes(mu.mem_read(PARSED, 16))
    mu.mem_write(dest, value)
    return dest


def intern(mu):
    s = _crt_cstr(mu, _crt_args(mu, 1)[0])
    return {b"one": FIRST, b"two": SECOND, b"three": THIRD, b"four": OTHER}.get(s, NEW)


def setup(old, flags, aliases, parsed):
    def init(w):
        v.state(old, flags, strings=aliases, current=scalar(1))(w)
        w.write(PARSED, parsed)
        w.ptr(DVAR, OLD_NAME)
        w.write(OLD_NAME, b"from_file\0")
        w.write(REGISTERED, b"registered\0")
        if old != 7:
            w.write(DVAR + 32, bytes(16))
            w.write(DVAR + 48, bytes(16))
    return init


def domain(kind):
    if kind == 5:
        return pair(-3, 3)
    if kind == 6:
        return pair(3, 0)
    return vector(-1., 1.)


CASES_BY_TYPE = [(0, scalar(1), scalar(2)), (1, vector(.25), vector(2.)),
                 (5, scalar(-1), scalar(-9)), (6, scalar(1), scalar(3)), (8, scalar(0), scalar(0x8030ffff))]
CASES_BY_TYPE += [(t, vector(.1, .2, .3, .4), vector(-3., .1, 2., -.75)) for t in (2, 3, 4, 9)]
CASES_BY_TYPE += [(7, pointer(p), pointer(FIRST)) for p in (FIRST, SECOND, THIRD, OTHER)]


def explicit():
    for kind, reset, parsed in CASES_BY_TYPE:
        for flags in (0, 0x2000, 0x4000043):
            for aliases in v.STRINGS[:5]:
                yield {"args": [DVAR, REGISTERED, kind, flags, reset, domain(kind)],
                       "setup": setup(7, 0x100, aliases, parsed)}


def reregister():
    for kind, reset, parsed in CASES_BY_TYPE:
        for old, flags in ((0, 0), (0, 2), (2, 1), (0, 0x100), (0x100, 0x100), (0x100, 0x101),
                           (0x100, 0), (0x101, 1), (0x101, 4), (0x101, 5), (0x101, 2), (0x103, 0x2001)):
            for aliases in (v.STRINGS[0], v.STRINGS[4]):
                yield {"args": [DVAR, REGISTERED, kind, flags, reset, domain(kind), b"description\0"],
                       "setup": setup(7, old, aliases, parsed)}
    for old in (0, 5, 8):
        for flags in (0, 1, 2, 5):
            yield {"args": [DVAR, REGISTERED, 5, flags, scalar(-2), domain(5), b"numeric\0"],
                   "setup": setup(old, 0x101, v.STRINGS[0], scalar(2))}


FAKES = {"CopyString": intern, "FreeString": noop, "Dvar_StringToValue": parse}
OBSERVE = {"CopyString": "s", "FreeString": "q", "Dvar_StringToValue": "xbvs"}
CASES = [
    v.case("MakeExplicitType", list(explicit()), fakes=FAKES, observe=OBSERVE),
    v.case("Reregister", list(reregister()),
           fakes=dict(FAKES, Dvar_SetVariant=noop, Dvar_SetLatchedValue=noop, Dvar_ValueToString=lambda mu: THIRD),
           observe=dict(OBSERVE, Dvar_SetVariant="qvi", Dvar_SetLatchedValue="qv", Dvar_ValueToString="qv")),
]
