"""Original result consumer differential comparison.

This comparison covers the faithful reconstruction only. The enhanced
implementation is excluded from this equivalence test. The fixture API
exists only inside the original-versus-reconstruction emulator.
"""
import struct
from harness import OBJECTS
from unicorn import x86_const as X

PLAYER = 0x143D60C20
STRIDE = 0x201E48
FIX = OBJECTS + 0x1800

def setup(c, hr, active, handle, store_user):
    def init(w):
        w.u64(PLAYER + c*STRIDE, handle)
        w.u64(0x143D60278, 0x23450000)
        w.u8(0x143D60288, 0x81)
        w.write(FIX, struct.pack("<III", hr, active, store_user))
    return init

def retrieve(mu):
    hr, active, _ = struct.unpack("<III", mu.mem_read(FIX, 12))
    out = mu.reg_read(X.UC_X86_REG_RDX)
    assert bytes(mu.mem_read(out, 0x68)) == bytes(0x68)
    if hr < 0x80000000:
        mu.mem_write(out + 0x12, bytes([active]))
    return hr

def store_user(mu):
    return struct.unpack("<I", mu.mem_read(FIX + 8, 4))[0]

def noop(mu):
    return 0

def case(c, hr, active, handle, store):
    slot = bytearray(0xe0)
    slot[0xbd] = c
    return {"args": [0, bytes(slot)], "setup": setup(c, hr, active, handle, store)}

CASES = [
    {"name": "sub_1401A3FD0", "ret": "void",
     "fakes": {"XStoreQueryGameLicenseResult": retrieve,
               "XUserIsStoreUser": store_user,
               "sub_14021F4A0": noop, "sub_1402205F0": noop,
               "sub_1401A47A0": noop,
               "XPackageRegisterPackageInstalled": noop,
               "sub_14043BCF0": noop, "XPackageEnumeratePackages": noop},
     # Stack addresses differ between implementations. Observe the stable
     # async block and original external call arguments instead.
     "observe": {"XStoreQueryGameLicenseResult": "q",
                 "XUserIsStoreUser": "q", "sub_14021F4A0": "",
                 "sub_1402205F0": "iiii", "sub_1401A47A0": "i",
                 "XPackageRegisterPackageInstalled": "qqqq",
                 "sub_14043BCF0": "qiq", "XPackageEnumeratePackages": "iiqq"},
     "inputs": [case(c, hr, active, h, s)
                for c in (0, 1) for hr in (0, 1, 0x80004005, 0x80070057)
                for active in (0, 1) for h in (0, 0x12345678) for s in (0, 1)]},
]
