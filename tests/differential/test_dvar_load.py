"""Exercise saved dvar streams through the Store's length reads and registry lookup."""
import struct
import zlib

from harness import OBJECTS, _crt_args
import test_dvar_registry as registry
from test_dvar_variant import DVAR, NEW, noop, state
from test_dvar_write import pointed_string

STREAM = OBJECTS + 0x12000


def chunk(s):
    return struct.pack("<i", len(s)) + s


def stream(pairs, end=-1):
    return b"".join(chunk(name) + chunk(value) for name, value in pairs) + struct.pack("<i", end)


def read(mu):
    file, size, dest = _crt_args(mu, 3)
    cursor = struct.unpack("<Q", mu.mem_read(file, 8))[0]
    if size:
        mu.mem_write(dest, bytes(mu.mem_read(cursor, size)))
    mu.mem_write(file, struct.pack("<Q", cursor + size))
    return 0


def setup(data, existing, busy):
    def init(w):
        registry.registry(writers=busy)(w)
        state(5, existing, name=b"known")(w)
        bucket = sum((119 + i) * c for i, c in enumerate(b"known")) & 1023
        w.ptr(registry.HASH + bucket * 8, DVAR)
        w.ptr(DVAR + 88, 0)
        w.u32(0x14056B170 + 4 * 12, zlib.crc32(b"fixture"))
        w.ptr(registry.FILE, STREAM)
        w.write(STREAM, data)
        # Com_Error exits without returning to the caller.
        stop.machine = w.m
    return init


def stop(mu):
    stop.machine.end_call()
    return 0


DATA = [
    stream([]), stream([], -2), stream([(b"", b"")]), stream([(b"new", b"123")]),
    stream([(b"KnoWn", b"42"), (b"known", b"-1")]),
    stream([(b"ignored", b"x"), (b"Fixture", b"pass"), (b"known", b"37")]),
    stream([(b"n" * 1023, b"x" * 1023)]),
    struct.pack("<i", 1024), chunk(b"known") + struct.pack("<i", 1024),
]


def loader(name, masks):
    return registry.case(name, [
        {"args": [registry.FILE, *mask], "setup": setup(data, existing, busy)}
        for data in DATA for existing, busy in ((0, 0), (0x10, 1)) for mask in masks],
        fakes={"MemFile_ReadData": read, "Dvar_SetVariant": noop, "Dvar_RegisterNew": lambda mu: NEW, "Com_Error": stop},
        observe={"MemFile_ReadData": "qq", "Dvar_SetVariant": "qdi", "Com_Error": "is",
                 "Dvar_RegisterNew": ("s", "b", "i", pointed_string, "v", "s")})


CASES = [loader("LoadDvarsAddFlags", [[0], [0x10], [0x8504], [0xffffffff]]),
         loader("LoadDvars", [[]]), loader("LoadScriptInfo", [[]])]
