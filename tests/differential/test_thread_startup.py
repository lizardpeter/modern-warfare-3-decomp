"""Run the Store's thread setup with deterministic Win32 calls. No native thread is created."""
import struct

from harness import OBJECTS, TLS_BLOCK, X, _crt_args

BASE = 0x144B91000
THREAD_VALUES = BASE + 0x130
IDS, ENTRIES, HANDLES = BASE + 0x290, BASE + 0x2D0, BASE + 0x330
CALLBACK = 0x1403130D0  # mapped address substituted only in these inputs
CREATE, EVENT, RESUME, SUSPEND, PRIORITY, SLEEP, WAIT = ("kernel32.dll!" + name for name in
    ("CreateThread", "CreateEventA", "ResumeThread", "SuspendThread", "SetThreadPriority", "Sleep", "WaitForSingleObject"))


def create_thread(mu):
    sp = mu.reg_read(X.UC_X86_REG_RSP)
    id_pointer = struct.unpack("<Q", mu.mem_read(sp + 48, 8))[0]
    if create_thread.handle:
        create_thread.machine.program_write(id_pointer, struct.pack("<I", 0x56aa5))
    return create_thread.handle


def create_event(mu):
    create_event.index += 1
    return 0x4200000000 + create_event.index if create_event.success else 0


def sleep(mu):
    sleep.time = (sleep.time + _crt_args(mu, 1)[0]) & 0xffffffff
    if sleep.release:
        for offset in (0x2BC, 0x2C8, 0x2CC):
            mu.mem_write(BASE + offset, bytes(4))
    return 0


def fixture(args, handle=0x12300004567, events=True, owner=0, main=0, db=0, release=False):
    def init(w):
        create_thread.machine = w.m
        create_thread.handle = handle
        create_event.success = events
        create_event.index = 0
        sleep.release = release
        sleep.time = 0xfffffffe
        w.u32(BASE + 0x2BC, db)
        w.u32(BASE + 0x2C8, owner)
        w.u32(BASE + 0x2CC, main)
        w.ptr(BASE + 0x3C8, 0x123456789)
        w.ptr(TLS_BLOCK + 0x20, OBJECTS + 0x1000)
        for i in range(4):
            w.ptr(OBJECTS + 0x1000 + 8 * i, 0x112233445566 + i)
        for i in range(11):
            w.ptr(ENTRIES + 8 * i, CALLBACK)
            w.ptr(HANDLES + 8 * i, 0x222200000000 + i)
            w.u32(IDS + 4 * i, 0x123 + i)
            w.u32(BASE + 0x388 + 4 * i, 0x7f)
            w.write(THREAD_VALUES + 32 * i, bytes([0xaa]) * 32)
    return {"args": args, "setup": init}


def ok(mu):
    return 1


def case(name, inputs, ret="void"):
    return {"name": name, "inputs": inputs, "ret": ret, "builds": ["iw5mp_ship"],
            "fakes": {CREATE: create_thread, EVENT: create_event, RESUME: ok, SUSPEND: ok, PRIORITY: ok,
                      "SetThreadName": ok, SLEEP: sleep, WAIT: ok, CALLBACK: ok, "Sys_Milliseconds": lambda mu: sleep.time},
            "observe": {CREATE: "qqqqiq", EVENT: "qiiq", RESUME: "q", SUSPEND: "q", PRIORITY: "qi",
                        "SetThreadName": "is", SLEEP: "i", WAIT: "qi", CALLBACK: "i", "Sys_Milliseconds": ""}}


def spawn(args):
    return [fixture(args, handle=h, events=e) for h in (0, 0x12340000001) for e in (False, True)]


CONTEXTS = [fixture([i]) for i in range(11)]
CASES = [
    case("Sys_SetValue", [fixture([k, v]) for k in range(4) for v in (0, 0x1234567887654321)]),
    case("Sys_GetValue", [fixture([k]) for k in range(4)], "uint64"),
    case("Com_InitThreadData", CONTEXTS),
    case("Sys_ThreadMain", CONTEXTS, "uint"),
    case("Sys_SuspendThread", CONTEXTS),
    case("Sys_ResumeThread", CONTEXTS),
    case("Sys_CreateThread", [item for i in range(11) for item in spawn([0x12345678abcd, i])]),
    case("Sys_SpawnWorkerThread", spawn([CALLBACK, 0]) + spawn([CALLBACK, 1]), "bool"),
    case("Sys_InitCmdEvents", spawn([])),
    case("Sys_SyncDatabase", [fixture([])]),
    case("Sys_WaitServer", [fixture([], owner=n) for n in (0, 1, 2, 3, 0xffffffff)], "int"),
    case("Sys_WaitStartServer", [fixture([timeout], owner=n, main=m, db=d, release=release)
         for timeout in (0, 1, 3, -1) for n in (0, 1, 2, 3) for m, d in ((0, 0), (1, 0), (0, 1), (1, 1))
         for release in (False, True)], "int"),
] + [case("Sys_Spawn" + kind + "Thread", spawn([CALLBACK]), "bool")
     for kind in ("Cinematics", "Database", "Mjpeg", "Render", "Server", "Stream")]
