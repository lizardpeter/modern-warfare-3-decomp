"""Faithful Store gamer-picture task submission/completion.
Provider calls are modeled only in the differential emulator.
"""
import struct
from harness import OBJECTS
from unicorn import x86_const as X

PLAYER = 0x143D60C20
STRIDE = 0x201E48
GROUP = 0x143F62B00
SLOT = GROUP + 8
FIXTURE = OBJECTS + 0x200


def fixture_u32(mu, offset):
    return struct.unpack("<I", mu.mem_read(FIXTURE + offset, 4))[0]


def alloc(mu):
    return SLOT if fixture_u32(mu, 0) else 0


def submit(mu):
    return fixture_u32(mu, 4)


def release(mu):
    return 0


def result_size(mu):
    mu.mem_write(mu.reg_read(X.UC_X86_REG_RDX), struct.pack("<Q", 123))
    return fixture_u32(mu, 4)


def picture_result(mu):
    hr = fixture_u32(mu, 8)
    if hr < 0x80000000:
        mu.mem_write(mu.reg_read(X.UC_X86_REG_R8), b"picture")
        mu.mem_write(mu.reg_read(X.UC_X86_REG_R9), struct.pack("<Q", 7))
    return hr


def setup(controller, have_slot, hr, result_hr=0):
    def init(w):
        w.u64(PLAYER + controller * STRIDE, 0x12340000 + controller)
        w.write(SLOT, bytes(0xe0))
        w.u64(SLOT + 0x18, PLAYER + controller * STRIDE)
        w.write(FIXTURE, struct.pack("<III", have_slot, hr, result_hr))
    return init


CASES = [
    {"name": "sub_1401A5B90", "faithful_enhanced": True, "ret": "int",
     "fakes": {"sub_14027EAE0": alloc, "sub_14027E860": release,
               "XUserGetGamerPictureAsync": submit},
     "observe": {"sub_14027EAE0": "qii", "sub_14027E860": "q",
                 "XUserGetGamerPictureAsync": "qiq"},
     "inputs": [{"args": [c], "setup": setup(c, available, hr)}
                for c in (0, 1) for available in (0, 1)
                for hr in (0, 1, 0x80004005, 0x80070057)]},
    {"name": "sub_1401A5C20", "faithful_enhanced": True, "ret": "void",
     "fakes": {"XUserGetGamerPictureResultSize": result_size,
               "XUserGetGamerPictureResult": picture_result},
     "observe": {"XUserGetGamerPictureResultSize": "q",
                 "XUserGetGamerPictureResult": "qiq"},
     "inputs": [{"args": [SLOT], "setup": setup(c, 1, hr, result_hr)}
                for c in (0, 1) for hr in (0, 0x80004005)
                for result_hr in (0, 0x80070057)]},
]
