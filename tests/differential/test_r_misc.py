"""Smaller PC pieces that hold Direct3D objects or ask a driver: gfx_d3d/r_workercmds.cpp's fence checks (Store 14020A280,
140209DF0, 140209D20, 140209E50), gfx_d3d/r_texturemem.cpp (140208960, 140208AF0, 140208C30, their callbacks 140208910 and
140208940, and 1402088E0), mjpeg/mjpeg.cpp's screenshot frames (140217320, 140217490, 1402174A0) and the random rotations
texture (sub_1401B9370, 1401B9370).

DirectDraw is a fake ddraw.dll: LoadLibraryA and GetProcAddress hand out stubs, whose answers are lists in OBJECTS;
DirectDrawEnumerateExA calls back from a small piece of code the setup writes there, so the callbacks run for real.
"""
import math
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

DATA, STATE = D.OBJECTS + 0x40000, D.OBJECTS + 0x1000
CASES = []


def case(name, inputs, ret="void", fakes=None, imports=None):
    CASES.append({"name": name, "ret": ret, "builds": ["iw5mp_ship"], "fakes": fakes or {}, "imports": imports or {},
                  "inputs": inputs})


def reg(mu, i):
    return mu.reg_read(((X.UC_X86_REG_RCX,) + D.REGS)[i])


def give(mu, value):
    mu.reg_write(X.UC_X86_REG_RAX, value & 0xFFFFFFFFFFFFFFFF)


# ---- the worker commands' checks
def fence_world(fence, result, counts=()):
    def run(w):
        D.make_device(w)
        objects = D.make_objects(w, 1)
        w.m.on_import("IDirect3DObject9#7", D._logger(w.m, "GetData", 3, lambda mu: result))
        w.write(0x144440B80, struct.pack("<Q", DATA))
        w.write(DATA + 0x419C8, struct.pack("<Q", objects[0] if fence else 0))
        for i in range(25):
            w.write(0x14486CB80 + 0x80 * i, bytes(0x80))
        for kind, in_size, out_size in counts:
            w.write(0x14486CB80 + 0x80 * kind + 0xC, struct.pack("<ii", in_size, out_size))
    return run


FENCES = [(0, 0), (1, 0), (1, 1), (1, 0x88760868), (1, 0x80004005), (1, 2)]
for check in ("R_EndFencePending", "R_EndFenceBusy"):
    case(check, [{"args": [0], "setup": fence_world(f, r)} for f, r in FENCES], "int")
for check in ("R_MarkDrawPending", "R_GenerateGlassVertsNeedsToWait"):
    case(check, [{"args": [0], "setup": fence_world(f, r, ((k, n, o),))} for f, r in FENCES
                 for k in (11, 12, 13, 18, 19, 20, 21) for n, o in ((0, 5), (1, 0), (-1, 0))], "int")


# ---- the card's memory. STATE: how often GetAvailableVidMem was called (u32), then (result, total) per call; STATE + 0x100:
# the results of DirectDrawCreateEx, SetCooperativeLevel, CreateWindowExA, LoadLibraryA and Direct3D's memory in bytes.
DDRAW, DDRAW_VTABLE, ENUMERATE = STATE + 0x200, STATE + 0x300, STATE + 0x400
MODULE = 0x7FF812340000


def setting(mu, i):
    return struct.unpack("<I", bytes(mu.mem_read(STATE + 0x100 + 4 * i, 4)))[0]


def create_ex(mu):
    iid = bytes(mu.mem_read(reg(mu, 2), 16)).hex()
    D.log_line(mu, f"DirectDrawCreateEx {reg(mu, 0):#x} [{iid}] {reg(mu, 3):#x}")
    if not setting(mu, 0) >> 31:
        D.STATE["machine"].program_write(reg(mu, 1), struct.pack("<Q", DDRAW))
    give(mu, setting(mu, 0))


def available(mu):
    turn = struct.unpack("<I", bytes(mu.mem_read(STATE, 4)))[0]
    result, total = struct.unpack("<II", bytes(mu.mem_read(STATE + 4 + 8 * min(turn, 7), 8)))
    D.log_line(mu, f"GetAvailableVidMem [{bytes(mu.mem_read(reg(mu, 1), 16)).hex()}]")
    m = D.STATE["machine"]
    m.program_write(STATE, struct.pack("<I", turn + 1))
    m.program_write(reg(mu, 2), struct.pack("<I", total))
    m.program_write(reg(mu, 3), struct.pack("<I", 1))
    give(mu, result)


def load_library(m, mu):
    D.log_line(mu, f"LoadLibraryA {m.read_cstr(reg(mu, 0))!r}")
    give(mu, MODULE if setting(mu, 3) else 0)


def get_proc(m, mu):
    name = m.read_cstr(reg(mu, 1))
    D.log_line(mu, f"GetProcAddress {reg(mu, 0):#x} {name!r}")
    give(mu, {b"DirectDrawCreateEx": m.com_stubs("DirectDrawCreateEx", 1)[0], b"DirectDrawEnumerateExA": ENUMERATE}[name])


def create_window(m, mu):
    stack = struct.unpack("<8Q", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RSP) + 0x28, 64)))
    D.log_line(mu, f"CreateWindowExA {reg(mu, 0) & 0xFFFFFFFF:#x} {m.read_cstr(reg(mu, 1))!r} {m.read_cstr(reg(mu, 2))!r} "
                   f"{reg(mu, 3) & 0xFFFFFFFF:#x} " + " ".join(f"{v & 0xFFFFFFFF:#x}" for v in stack[:4]) +
               " " + " ".join(f"{v:#x}" for v in stack[4:]))
    give(mu, 0x5150 if setting(mu, 2) else 0)


def plain(name, count, result=1):
    def run(m, mu):
        D.log_line(mu, name + "".join(f" {reg(mu, i):#x}" for i in range(count)))
        give(mu, result)
    return run, 0


def enumerate_code(devices):
    """DirectDrawEnumerateExA(callback, context, flags): calls callback(guid, description, name, context, monitor) for
    each (guid, monitor)."""
    code = b"\x53\x56\x48\x83\xEC\x38" + b"\x48\x89\xCB\x48\x89\xD6"  # push rbx, rsi; sub rsp, 0x38; rbx = rcx; rsi = rdx
    for guid, monitor in devices:
        code += b"\x48\xB8" + struct.pack("<Q", monitor) + b"\x48\x89\x44\x24\x20"  # [rsp + 0x20] = monitor
        code += b"\x48\xB9" + struct.pack("<Q", guid) + b"\x48\xBA" + struct.pack("<Q", STATE + 0x180)
        code += b"\x49\xB8" + struct.pack("<Q", STATE + 0x190) + b"\x49\x89\xF1\xFF\xD3"  # r9 = rsi; call rbx
    return code + b"\x31\xC0\x48\x83\xC4\x38\x5E\x5B\xC3"


def memory_world(totals, library=1, created=0, cooperative=0, window=1, device_bytes=512 << 20, devices=((0, 0),), best=0):
    def run(w):
        D.make_device(w, {"GetAvailableTextureMem": lambda mu: setting(mu, 4)})
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        answers = list(totals) + [totals[-1]] * (8 - len(totals))
        w.write(STATE, struct.pack("<I", 0) + b"".join(struct.pack("<II", *a) for a in answers))
        w.write(STATE + 0x100, struct.pack("<5I", created, cooperative, window, library, device_bytes))
        w.write(STATE + 0x180, b"description\0\0\0\0\0name\0")
        stubs = w.m.com_stubs("IDirectDraw7", 30)
        w.write(DDRAW_VTABLE, struct.pack("<30Q", *stubs))
        w.write(DDRAW, struct.pack("<Q", DDRAW_VTABLE))
        w.write(ENUMERATE, enumerate_code(devices))
        w.m.mu.ctl_remove_cache(ENUMERATE, ENUMERATE + 0x400)
        w.m.com_stubs("DirectDrawCreateEx", 1)
        w.m.on_import("DirectDrawCreateEx#0", create_ex)
        w.m.on_import("IDirectDraw7#2", lambda mu: D.log_line(mu, "ddraw.Release"))
        w.m.on_import("IDirectDraw7#20", lambda mu: (D.log_line(
            mu, f"SetCooperativeLevel {reg(mu, 1):#x} {reg(mu, 2) & 0xFFFFFFFF:#x}"), give(mu, setting(mu, 1))))
        w.m.on_import("IDirectDraw7#23", available)
        w.write(0x144861C38, struct.pack("<Q", MODULE))
        w.write(0x144861C30, struct.pack("<I", best))
        w.write(STATE + 0x1F0, struct.pack("<I", 0x00300000))
    return run


MEMORY_IMPORTS = {"kernel32.dll!LoadLibraryA": (load_library, 0), "kernel32.dll!GetProcAddress": (get_proc, 0),
                  "kernel32.dll!FreeLibrary": plain("FreeLibrary", 1),
                  "kernel32.dll!GetModuleHandleA": plain("GetModuleHandleA", 1, 0x140000000),
                  "user32.dll!CreateWindowExA": (create_window, 0), "user32.dll!DestroyWindow": plain("DestroyWindow", 1)}
FAIL = 0x80004005
MB = 1 << 20
AVAILABLE = [memory_world([(0, 0)], library=0)]
AVAILABLE += [memory_world([(0, total)], device_bytes=left) for left in (512 * MB, 4095 * MB, 0) for total in (
    1, MB, MB + 1, 3 * MB, 33 * MB, 95 * MB, 96 * MB, 97 * MB, 200 * MB, 224 * MB, 256 * MB, 2048 * MB, 0xFFF00000, 0xFFFFFFFF)]
AVAILABLE += [memory_world(t, created=c, devices=d, window=win, cooperative=co) for c in (0, FAIL) for win, co in
              ((1, 0), (0, 0), (1, FAIL)) for d in ((), ((0, 0),), ((0x1111, 0), (0x2222, 9), (0x3333, 0)))
              for t in ([(0, 0)], [(FAIL, 7 * MB), (0, 64 * MB)], [(0, 0), (0, 0), (0, 128 * MB)],
                        [(0, 0), (FAIL, 5), (0, 0), (0, 40 * MB), (0, 80 * MB)],
                        [(0, 0), (0, 0), (0, 0), (0, 0), (0, 50 * MB), (0, 20 * MB)])]
case("R_AvailableTextureMemory", [{"args": [], "setup": s} for s in AVAILABLE], "uint", imports=MEMORY_IMPORTS)
case("sub_1402088E0", [{"args": [], "setup": memory_world([(0, 64 * MB)], best=b)} for b in (0, 47, 48, 49, 0x80000000)],
     "uint", imports=MEMORY_IMPORTS)
ONE = [memory_world([(r, 100 * MB)], created=c, cooperative=co, window=win) for r in (0, 1, FAIL) for c in (0, FAIL)
       for co in (0, FAIL) for win in (0, 1)]
for name in ("sub_140208C30", "sub_140208AF0"):
    case(name, [{"args": [guid, STATE + 0x180], "setup": s} for s in ONE for guid in (0, 0x1234567890)], "uint",
         imports=MEMORY_IMPORTS)
for name in ("sub_140208910", "sub_140208940"):
    case(name, [{"args": [0xABC, STATE + 0x180, STATE + 0x190, STATE + 0x1F0, monitor], "setup": memory_world([(0, t)])}
                for monitor in (0, 5) for t in (0, 0x2FFFFF, 0x300000, 0x300001, 0xF0000000)], "int", imports=MEMORY_IMPORTS)


# ---- the screenshot's frames
FRAME, RESOLVED = 0x1448CD4E0, 0x1448CD4E8


def shot_world(made, samples, stretch=0):
    def run(w):
        D.make_device(w, {"StretchRect": lambda mu: stretch})
        objects = D.make_objects(w, 6, 0, {i: (0x77000000 + i, 4096, 0) for i in range(6)})

        def desc(mu):
            D.STATE["machine"].program_write(D._arg(mu, 0), struct.pack("<8I", 0x16, 1, 1, 0, samples, 3, 800, 600))
            return 0
        w.m.on_import("IDirect3DObject9#12", D._logger(w.m, "GetDesc", 1, desc))
        w.write(FRAME, struct.pack("<QQ", objects[4] if made else 0, objects[5] if made else 0))
        w.write(0x1448CD4D0, struct.pack("<QQ", 0xAAA, 0xBBB))
        w.write(0x1448CD4F8, struct.pack("<Q", 0))
    return run


case("sub_140217320", [{"args": [D.DEVICE, D.OBJECTS_AT + 0x40 * 3], "setup": shot_world(m, s, r)}
                       for m in (0, 1) for s in (0, 4) for r in (0, 1, 0x8876086C)],
     imports={"kernel32.dll!ReleaseSemaphore": plain("ReleaseSemaphore", 3),
              "kernel32.dll!WaitForSingleObject": plain("WaitForSingleObject", 2, 0)})
case("sub_140217490", [{"args": [], "setup": shot_world(m, 0)} for m in (0, 1)], "bool")
case("sub_1402174A0", [{"args": [], "setup": shot_world(1, 0)}])


# ---- the random rotations. sinf and cosf are the CRT's: modelled, as both sides call the same import.
def crt_float(fn):
    def run(m, mu):
        x = struct.unpack("<f", struct.pack("<I", mu.reg_read(X.UC_X86_REG_XMM0) & 0xFFFFFFFF))[0]
        mu.reg_write(X.UC_X86_REG_XMM0, struct.unpack("<I", struct.pack("<f", fn(x)))[0])
    return run, 0


def rotations_world(w):
    D.make_device(w)
    objects = D.make_objects(w, 1)

    def lock(mu):
        D.log_line(mu, f"LockRect {D._arg(mu, 0) & 0xFFFFFFFF:#x} {D._arg(mu, 2):#x} {D._arg(mu, 3) & 0xFFFFFFFF:#x}")
        D.STATE["machine"].program_write(D._arg(mu, 1), struct.pack("<iiQ", 64, 0, STATE + 0x100))
        give(mu, 0)
    w.m.on_import("IDirect3DObject9#19", lock)
    w.m.on_import("IDirect3DObject9#20", D._logger(w.m, "UnlockRect", 1, None))
    w.write(STATE, struct.pack("<Q", objects[0]) + bytes(0x20))
    w.write(STATE + 0x100, b"\x5C" * 0x80)


MATH = "api-ms-win-crt-math-l1-1-0.dll!"
case("sub_1401B9370", [{"args": [STATE], "setup": rotations_world}],
     imports={MATH + "sinf": crt_float(math.sin), MATH + "cosf": crt_float(math.cos)})
