"""Original player record initialization and Store query submission.
External provider responses exist only as differential test inputs.
"""
import struct
from harness import OBJECTS
from unicorn import x86_const as X

PLAYER = 0x143D60C20
STRIDE = 0x201E48
GROUP = 0x143D5E670
SLOT = GROUP + 8
CONTEXT = 0x143D60278
LICENSE = 0x143D60288
REGISTRATION = 0x143F62AF8
FIX = OBJECTS + 0xc00
RCX, RDX, R8, R9 = X.UC_X86_REG_RCX, X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9

def value(mu, i):
    return struct.unpack("<I", mu.mem_read(FIX+i*4, 4))[0]

def noop(mu):
    return 0

def setup_query(c, initial, action, pending, available, hr):
    def init(w):
        w.u64(PLAYER+c*STRIDE, 0x12340000+c)
        w.u64(CONTEXT, initial)
        w.u8(LICENSE, 0x83)
        w.write(SLOT, bytes(0xe0))
        w.u8(SLOT+0xbd, c)
        w.write(FIX, struct.pack("<4I", action, pending, available, hr))
    return init

def create_context(mu):
    action = value(mu, 0)
    if action == 1:
        mu.mem_write(mu.reg_read(RDX), struct.pack("<Q", 0x23450000))
    elif action == 2:
        mu.mem_write(mu.reg_read(RDX), bytes(8))
    return 0 if action == 1 else 0x80004005

def query_pending(mu):
    return value(mu, 1)

def alloc(mu):
    return SLOT if value(mu, 2) else 0

def query_result(mu):
    return value(mu, 3)

def record_setup(c, handle):
    def init(w):
        w.u64(PLAYER+c*STRIDE, handle)
        w.write(PLAYER+c*STRIDE+0x200028, bytes([0xa5])*120)
    return init

def initialize_setup(c, fail_stage, already_registered, hr):
    def init(w):
        player = PLAYER+c*STRIDE
        w.write(player, bytes(0x28))
        w.write(player+0x200028, bytes(120))
        w.write(player+0x201de0, bytes(0x68))
        w.u64(REGISTRATION, 0x123 if already_registered else 0)
        w.write(FIX, struct.pack("<II", fail_stage, hr))
    return init

def stage(i, reg=None, output=None):
    def fake(mu):
        if value(mu, 0) == i:
            return value(mu, 1)
        if reg is not None:
            mu.mem_write(mu.reg_read(reg), output)
        return 0
    return fake

# The original bulk zeroing helper is observed with its exact size. Both
# fixtures start with zeroed observable fields; the provider calls are not
# real services and no synthetic response is linked into the game.
PROVIDERS = {
    "sub_14036A090": stage(1, RDX, struct.pack("<Q", 0x23450000)),
    "sub_14036A250": stage(2, RDX, struct.pack("<Q", 0x76543210)),
    "XUserGetGamertag": stage(3, R9, b"fixture\0"),
    "XUserGetState": stage(4, RDX, struct.pack("<I", 0)),
    "XUserGetAgeGroup": stage(5, RDX, struct.pack("<I", 2)),
    "XUserGetIsGuest": stage(6, RDX, b"\0"),
    "sub_1401A5B90": stage(7),
    "XUserRegisterForChangeEvent": stage(8, R9, struct.pack("<Q", 0x9876)),
}
OBSERVE = {
    "sub_14030E340": "qiq", "sub_1401A2A80": "",
    "sub_14036A090": "qq", "sub_14036A250": "qq",
    "XUserGetGamertag": "qiiq", "XUserGetState": "qq",
    "XUserGetAgeGroup": "qq", "XUserGetIsGuest": "qq",
    "sub_1401A6250": "iii", "sub_1401A4400": "i",
    "sub_1401A5B90": "i", "XUserRegisterForChangeEvent": "qqqq",
    "sub_140277840": "i", "sub_1401A3600": "i", "sub_1402C7C60": "i",
    "sub_1401A2500": "i", "sub_1401A6020": "i",
}
FAKES = dict(PROVIDERS, **{n: noop for n in OBSERVE if n not in PROVIDERS})

CASES = [
    {"name": "sub_1401A4400", "faithful_enhanced": True, "ret": "void",
     "fakes": {"XStoreCreateContext": create_context,
               "sub_14027EC30": query_pending, "sub_14027EAE0": alloc,
               "XStoreQueryGameLicenseAsync": query_result,
               "sub_14027E860": noop, "sub_1401A47A0": noop},
     "observe": {"XStoreCreateContext": "qq", "sub_14027EC30": "qii",
                 "sub_14027EAE0": "qii", "XStoreQueryGameLicenseAsync": "qq",
                 "sub_14027E860": "q", "sub_1401A47A0": "i"},
     "inputs": [{"args": [c], "setup": setup_query(c, initial, action, p, a, hr)}
                for c in (0, 1) for initial in (0, 0x34560000)
                for action in (0, 1, 2) for p in (0, 1) for a in (0, 1)
                for hr in (0, 0x80004005)]},
    {"name": "sub_1401A4CD0", "ret": "uint64",
     "inputs": [{"args": [c], "setup": record_setup(c, handle)}
                for c in (0, 1) for handle in (0, 0x12345678, 0x100000000)]},
    {"name": "sub_1401A5E40", "ret": "void",
     "inputs": [{"args": [c], "setup": record_setup(c, 0)}
                for c in (0, 1)]},
    {"name": "sub_1401A5A10", "faithful_enhanced": True, "ret": "int",
     "fakes": FAKES, "observe": OBSERVE,
     "inputs": [{"args": [c, 0x12340000+c],
                 "setup": initialize_setup(c, fail, registered, hr)}
                for c in (0, 1) for fail in range(9)
                for registered in (0, 1) for hr in (0x80004005, 0x80070057)]},
]
