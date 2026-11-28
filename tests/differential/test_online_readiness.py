"""Original Store readiness/terminal-failure behavior; no runtime overrides.

The harness compares the original and faithful functions against the same
synthetic fixture inputs. External service calls are modeled only inside
the differential emulator; production entitlement behavior is unchanged.
"""
import struct
from harness import OBJECTS
from unicorn import x86_const as X

PLAYER = 0x143D60C20
STRIDE = 0x201E48
LICENSE = 0x143D60288
FIXTURE = OBJECTS + 0x100

def setup_state(controller, state, license_byte, handle=0, ready=0):
    def setup(w):
        w.u32(PLAYER + controller * STRIDE + 0x18, state)
        w.u64(PLAYER + controller * STRIDE, handle)
        w.u8(LICENSE, license_byte)
        w.u8(FIXTURE, ready)
    return setup

def read_fixture(mu):
    return mu.mem_read(FIXTURE, 1)[0]

def noop(mu):
    return 0

def status_input(mask, controller):
    # Include noncanonical nonzero AL values and nonzero upper EAX bytes
    # in the two full-width integer checks.
    values = [0] * 11
    for i in range(11):
        if mask & (1 << i):
            values[i] = 0x100 if i in (1, 4) else (1 if i == 0 else 0x81)
    def setup(w):
        w.write(FIXTURE, struct.pack("<11I", *values))
    return {"args": [controller], "setup": setup}

CHECKS = (
    ("sub_1403386A0", "i"),
    ("sub_140338740", "i"),
    ("sub_140277480", ""),
    ("sub_140274C90", ""),
    ("sub_140116FF0", ""),
    ("sub_1402774D0", "i"),
    ("sub_14026ECB0", ""),
    ("sub_14026FE30", ""),
    ("sub_14026FE40", ""),
    ("sub_140279870", "i"),
    ("sub_1402C6AB0", ""),
)

def fixture_value(i):
    return lambda mu: struct.unpack("<I", mu.mem_read(FIXTURE + i*4, 4))[0]

def failure_input(controller, handle, store_user, callback):
    slot = bytearray(0xe0)
    slot[0xbd] = controller
    return {
        "args": [bytes(slot)] if callback else [controller],
        "setup": setup_state(controller, 0, 1, handle, store_user),
    }

# A model of the external API is only used for observing original failure
# paths; none of these test fixtures is linked into the runtime DLL.
FAIL_FAKES = {"sub_14021F4A0": noop, "XUserIsStoreUser": read_fixture,
              "sub_1402205F0": noop}
FAIL_OBSERVE = {"sub_14021F4A0": "", "XUserIsStoreUser": "q",
                "sub_1402205F0": "iiii"}

CASES = [
    {"name": "sub_1401A43F0", "ret": "uchar",
     "inputs": [{"args": [], "setup": setup_state(0, 0, b)}
                for b in (0, 1, 2, 0x80, 0xff)]},
    {"name": "sub_1401A4D80", "ret": "bool",
     "inputs": [{"args": [c], "setup": setup_state(c, s, 0)}
                for c in (0, 1) for s in (0, 1, 2, 0x100, 0xffffffff)]},
    {"name": "sub_1403386A0", "ret": "bool",
     "fakes": {"sub_1400B1770": read_fixture},
     "observe": {"sub_1400B1770": "i"},
     "inputs": [{"args": [c], "setup": setup_state(c, s, l, ready=r)}
                for c in (0, 1) for s in (0, 1, 0xffffffff)
                for l in (0, 1, 0x80) for r in (0, 1, 0x80)]},
    {"name": "sub_140220CD0", "ret": "uint",
     "fakes": {name: fixture_value(i) for i, (name, _) in enumerate(CHECKS)},
     "observe": dict(CHECKS),
     "inputs": [status_input(mask, c)
                for c in (0, 1)
                for mask in (0, 0x7ff, 0x555, 0x2aa,
                             *(1 << i for i in range(11)),
                             *(0x7ff ^ (1 << i) for i in range(11)))]},
    {"name": "sub_1401A47A0", "faithful_enhanced": True, "ret": "void", "fakes": FAIL_FAKES,
     "observe": FAIL_OBSERVE,
     "inputs": [failure_input(c, h, s, False) for c in (0, 1)
                for h in (0, 0x12345678) for s in (0, 1)]},
    {"name": "sub_1401A3F60", "faithful_enhanced": True, "ret": "void",
     "fakes": dict(FAIL_FAKES, XAsyncGetStatus=noop),
     "observe": dict(FAIL_OBSERVE, XAsyncGetStatus="qb"),
     "inputs": [failure_input(c, h, s, True) for c in (0, 1)
                for h in (0, 0x12345678) for s in (0, 1)]},
]
