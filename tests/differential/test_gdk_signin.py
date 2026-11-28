"""Original sign-in and Store retry comparison; fixtures run only in Unicorn."""
import struct
from harness import OBJECTS
from unicorn import x86_const as X

PLAYER = 0x143D60C20
STRIDE = 0x201E48
GROUP = 0x143F62B00
STORE_GROUP = 0x143D5E670
STORE_CONTEXT = 0x143D60278
LICENSE = 0x143D60288
FIXTURE = OBJECTS + 0x400

def read_u32(mu, offset):
    return struct.unpack("<I", mu.mem_read(FIXTURE + offset, 4))[0]

def pending(mu):
    return read_u32(mu, 0)

def alloc(mu):
    return mu.reg_read(X.UC_X86_REG_RCX) + 8 if read_u32(mu, 4) else 0

def submit(mu):
    return read_u32(mu, 8)

def noop(mu):
    return 0

def setup(controller, state=1, license_byte=0, has_context=1,
          pending_task=0, available=1, hr=0, id_hr=0):
    def init(w):
        player = PLAYER + controller * STRIDE
        w.u32(player + 0x18, state)
        w.u32(player + 0x20, controller)
        w.u64(STORE_CONTEXT, 0x12345000 if has_context else 0)
        w.u8(LICENSE, license_byte)
        for group in (GROUP, STORE_GROUP):
            w.write(group + 8, bytes(0xe0))
            w.u8(group + 8 + 0xbd, controller)
            w.u64(group + 8 + 0x18, player)
        w.write(FIXTURE, struct.pack("<IIII", pending_task, available, hr, id_hr))
    return init

def add_result(mu):
    mu.mem_write(mu.reg_read(X.UC_X86_REG_RDX), struct.pack("<Q", 0x12340000))
    return read_u32(mu, 8)

def user_id(mu):
    hr = read_u32(mu, 12)
    if hr < 0x80000000:
        mu.mem_write(mu.reg_read(X.UC_X86_REG_RDX), struct.pack("<Q", 0x12345678))
    return hr

TASK_FAKES = {"sub_14027EC30": pending, "sub_14027EAE0": alloc,
              "sub_14027E860": noop}
TASK_OBSERVE = {"sub_14027EC30": "qii", "sub_14027EAE0": "qii",
                "sub_14027E860": "q"}

CASES = [
    {"name": "sub_1401A4700", "faithful_enhanced": True, "ret": "void",
     "fakes": dict(TASK_FAKES, XStoreQueryGameLicenseAsync=submit,
                   sub_1401A47A0=noop),
     "observe": dict(TASK_OBSERVE, XStoreQueryGameLicenseAsync="qq",
                     sub_1401A47A0="i"),
     "inputs": [{"args": [c], "setup": setup(c, has_context=context,
                 pending_task=p, available=a, hr=hr)}
                for c in (0, 1) for context in (0, 1) for p in (0, 1)
                for a in (0, 1) for hr in (0, 1, 0x80004005)]},
    {"name": "sub_1401A4DC0", "faithful_enhanced": True, "ret": "uchar",
     "fakes": dict(TASK_FAKES, XUserAddAsync=submit, sub_1401A4700=noop),
     "observe": dict(TASK_OBSERVE, XUserAddAsync="iq", sub_1401A4700="i"),
     "inputs": [{"args": [c], "setup": setup(c, state=s, license_byte=l,
                 pending_task=p, available=a, hr=hr)}
                for c in (0, 1) for s in (0, 1, 0xffffffff) for l in (0, 1)
                for p in (0, 1) for a in (0, 1) for hr in (0, 1, 0x80004005)]},
    {"name": "sub_1401A5EB0", "faithful_enhanced": True, "ret": "void",
     "fakes": {"XUserAddResult": add_result, "XUserGetId": user_id,
               "XUserCloseHandle": noop, "sub_1401A6100": noop,
               "sub_1401A5A10": noop},
     "observe": {"XUserAddResult": "q", "XUserGetId": "q",
                 "XUserCloseHandle": "q", "sub_1401A6100": "i",
                 "sub_1401A5A10": "iq"},
     "inputs": [{"args": [GROUP + 8], "setup": setup(c, hr=hr, id_hr=id_hr)}
                for c in (0, 1) for hr in (0, 0x80004005)
                for id_hr in (0, 1, 0x80070057)]},
]
