"""Original alternate user continuation with emulator-only provider fixtures."""
import struct
from harness import OBJECTS
from unicorn import x86_const as X

PLAYER = 0x143D60C20
STRIDE = 0x201E48
GROUP = 0x143F62B00
SLOT = GROUP + 8
NEXT = SLOT + 0xe0
STATE = 0x1448DA8F4
FIX = OBJECTS + 0x900

def read(mu, offset):
    return struct.unpack("<I", mu.mem_read(FIX+offset, 4))[0]

def alloc(mu):
    return NEXT if read(mu, 0) else 0

def submit(mu):
    return read(mu, 4)

def add_result(mu):
    mu.mem_write(mu.reg_read(X.UC_X86_REG_RDX), struct.pack("<Q", read(mu, 8)))
    return read(mu, 4)

def user_id(mu):
    return read(mu, 12)

def reason(mu):
    mu.mem_write(mu.reg_read(X.UC_X86_REG_RDX), struct.pack("<I", 0x17))
    return read(mu, 16)

def noop(mu):
    return 0

def setup(c, available=1, hr=0, user=0x12340000, id_hr=0,
          notification=0, has_record=1):
    def init(w):
        player = PLAYER+c*STRIDE
        w.u32(player+0x20, c)
        w.u32(STATE, 2)
        w.write(SLOT, bytes(0xe0))
        w.write(NEXT, bytes(0xe0))
        w.u64(SLOT+0x18, player if has_record else 0)
        w.write(FIX, struct.pack("<5I", available, hr, user, id_hr, notification))
    return init

CASES = [
    {"name": "sub_1401A6100", "ret": "int",
     "fakes": {"sub_14027EAE0": alloc, "sub_14027E860": noop,
               "XUserAddAsync": submit},
     "observe": {"sub_14027EAE0": "qii", "sub_14027E860": "q",
                 "XUserAddAsync": "iq"},
     "inputs": [{"args": [c], "setup": setup(c, a, hr)}
                for c in (0, 1) for a in (0, 1)
                for hr in (0, 1, 0x80004005)]},
    {"name": "sub_1401A59C0", "ret": "void",
     "fakes": {"sub_1403372E0": reason, "sub_1402205F0": noop},
     "observe": {"sub_1403372E0": "i", "sub_1402205F0": "iiii"},
     "inputs": [{"args": [SLOT], "setup": setup(c, notification=n, has_record=p)}
                for c in (0, 1) for n in (0, 1, 0x80) for p in (0, 1)]},
    {"name": "sub_1401A5F30", "ret": "void",
     "fakes": {"XUserAddResult": add_result, "XUserGetId": user_id,
               "XUserCloseHandle": noop, "sub_1401A5A10": noop,
               "sub_14027EAE0": alloc, "sub_14027E860": noop,
               "XUserResolveIssueWithUiAsync": submit},
     "observe": {"XUserAddResult": "q", "XUserGetId": "q",
                 "XUserCloseHandle": "q", "sub_1401A5A10": "iq",
                 "sub_14027EAE0": "qii", "sub_14027E860": "q",
                 "XUserResolveIssueWithUiAsync": "qsq"},
     "inputs": [{"args": [SLOT], "setup": setup(c, a, hr, u, ident)}
                for c in (0, 1) for a in (0, 1)
                for hr in (0, 1, 0x80004005)
                for u in (0, 0x12340000)
                for ident in (0, 0x80070057)]},
]
