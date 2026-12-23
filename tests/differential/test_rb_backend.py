"""gfx_d3d/rb_backend.cpp: R_CheckDvarModified (Store 1401D7100), RB_BeginFrame (1401A8B60) and the rest of the frame
(the later sections say what each covers).

The five r_texFilter dvars changed or not in every combination (the first changed one is cleared, R_SetTexFilter
runs once), dx's deviceLost on and off, hi-res shots, and a command-only frame. R_SetTexFilter,
sub_1401BC8F0 and sub_1401C2DB0 are logging fakes; the dvars, dx and the back end's globals are compared.
"""
import random
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

DVARS = D.OBJECTS + 0x2000
TEX_FILTER = (0x14442EB10, 0x14442EB18, 0x14442EB20, 0x14442EB28, 0x14442EB30)
DATA = D.OBJECTS + 0xA0000  # the back end data (0x41A88 bytes of it), below the device log


def logged(name):
    return lambda mu: D.log_line(mu, f"{name} {mu.reg_read(X.UC_X86_REG_RCX) & 0xFFFFFFFF:#x}")


FAKES = {"R_SetTexFilter": logged("R_SetTexFilter"), "sub_1401BC8F0": logged("sub_1401BC8F0"),
         "sub_1401C2DB0": logged("sub_1401C2DB0")}


def world(modified_mask, stop, hires, flags):
    def run(w):
        D.make_device(w)
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        for i, va in enumerate(TEX_FILTER):
            dvar = DVARS + 0x40 * i
            w.write(dvar, struct.pack("<QIBB2x", 0, 0, 0, modified_mask >> i & 1) + bytes(0x30))
            w.write(va, struct.pack("<Q", dvar))
        scale = DVARS + 0x200
        w.write(scale, bytes(0x10) + struct.pack("<f", 0.625) + bytes(0x2C))
        w.write(0x14442ED50, struct.pack("<Q", scale))
        w.write(0x1444326B8 + 0x3568, bytes([stop, 0]))
        w.write(0x1444324F0, struct.pack("<i", hires))
        w.write(0x14442F454, struct.pack("<i", 41))
        w.write(0x14418F0C8, struct.pack("<Ii", 30, 12))
        w.write(0x14418F160, struct.pack("<f", 1.0))
        w.write(DATA + 0x41A68, struct.pack("<I", flags))
    return run


CASES = [
    {"name": "R_CheckDvarModified", "ret": "bool", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [DVARS], "setup": world(m, 0, 0, 1)} for m in (0, 1)]},
    {"name": "RB_BeginFrame", "ret": "void", "builds": ["iw5mp_ship"], "fakes": FAKES,
     "inputs": [{"args": [DATA], "setup": world(m, stop, hires, flags)}
                for m in range(32) for stop in (0, 1) for hires, flags in ((0, 1), (1, 1), (0, 0), (0, 3))
                if m in (0, 1, 2, 4, 8, 16, 31) or stop == 0 and hires == 0 and flags == 1]},
]


# sub_1401DE540: forced or not, the frame data's end-of-scene flag, a scene open or not, a device or not.
END_FAKES = {n: logged(n) for n in ("sub_1401F3630", "sub_1401F5560", "sub_1401FBB30", "sub_1401FBB40",
                                    "sub_1401B00F0", "sub_1401FBB80", "sub_1401E04D0")}


def end_world(data, end_scene, in_scene, device):
    def run(w):
        D.make_device(w)
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE if device else 0))
        w.write(0x144440B80, struct.pack("<Q", DATA if data else 0))
        w.write(DATA + 0x41A80, struct.pack("<i", end_scene))
        w.write(0x1444326B8 + 0x3568, bytes([0, in_scene]))
        w.write(0x144435C88, struct.pack("<i", 77))
        w.write(0x144435C9C, struct.pack("<i", 70))
        w.write(0x14442F404, struct.pack("<i", 69))
    return run


CASES += [{"name": "sub_1401DE540", "ret": "void", "builds": ["iw5mp_ship"], "fakes": END_FAKES,
           "inputs": [{"args": [force], "setup": end_world(data, end, scene, device)}
                      for force in (0, 1) for data in (0, 1) for end in (0, 1) for scene in (0, 1) for device in (0, 1)]}]


# RB_SaveScreenCmd (1401ACC60) and RB_SetGammaRamp (1401ACFA0), on the global command buffer state and source.
G_STATE, G_SOURCE = 0x144191090, 0x144191C70
TIMES = 0x144431D48
COMMAND = D.OBJECTS + 0x3000


def save_world(slot, saved, now, tess, target):
    def run(w):
        D.make_device(w)
        objects = D.make_objects(w, 3)
        w.write(0x144760E00, b"".join(struct.pack("<QQQII", D.OBJECTS + 0x3200 if i == 0 else 0, 0xC0100000 + i, 0, 64, 64)
                                      for i in range(20)))
        w.write(D.OBJECTS + 0x3200, struct.pack("<Q", objects[2]) + bytes(32))
        w.write(TIMES, struct.pack("<8i", *(saved if i == slot else -1 for i in range(8))))
        w.write(G_SOURCE + 0x17C8, struct.pack("<i", now))
        w.write(G_STATE + 0x110, struct.pack("<Q", D.DEVICE))
        w.write(G_STATE + 0xBD8, struct.pack("<i", target))
        w.write(0x14418F0CC, struct.pack("<i", tess))
        w.write(COMMAND, struct.pack("<HHi", 9, 0x10, slot))
        w.write(COMMAND + 0x100, struct.pack("<Q", COMMAND))
    return run


def gamma_world(w):
    D.make_device(w)
    w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
    w.write(0x144435C24, struct.pack("<I", 2))


CASES += [
    {"name": "RB_SaveScreenCmd", "ret": "void", "builds": ["iw5mp_ship"], "fakes": {"RB_EndTessSurface": logged("tess")},
     "inputs": [{"args": [COMMAND + 0x100], "setup": save_world(slot, saved, 500, tess, target)}
                for slot in (0, 3) for saved in (499, 500) for tess in (0, 6) for target in (1, 7)]},
    {"name": "RB_SetGammaRamp", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [struct.pack("<256H", *((i * step + 7) & 0xFFFF for i in range(256)))], "setup": gamma_world}
                for step in (0, 1, 257)]},
]


# The back end's frame: RB_IsFinishReady (1401AC5D0), RB_SwapTimeout (1401A8B10), RB_Draw3D (1401A91A0),
# RB_CallExecuteRenderCommands (1401A8F40), RB_EndFrame (1401ABDA0) and RB_RenderCommandFrame (1401AC720).
#
# The waits run for real (the exe's R_ProcessWorkerCmdsWithTimeout calling the wait function under test, whose address
# is observed), as do R_InitCmdBufSourceState, R_SetRenderTarget and Sys_RenderCompleted. The 2D command handlers in
# the exe's table are fakes that log their command, may leave vertices in the batch, and move to the next command.
QUERY = D.OBJECTS + 0x4000       # the fake event query: vtable, then the answers GetData gives in order
CMDS = D.OBJECTS + 0x5000        # the 2D command list
ANSWERS = D.OBJECTS + 0x6000     # +0 R_CheckLostDevice's, +4 the clock, +8 what a Sleep does
VIEWS = D.OBJECTS + 0x7000
HANDLERS = {1: 0x1401AD1E0, 3: 0x1401ACC60, 25: 0x1401AC680}
R_GAMMA, R_IGNORE, R_BLACK = 0x14442EB00, 0x14442EAF8, 0x14442EB08
S_OK, S_FALSE, DEVICELOST, INVALIDCALL = 0, 1, 0x88760868, 0x8876086C


def u32(mu, va):
    return struct.unpack("<I", bytes(mu.mem_read(va, 4)))[0]


def u64(mu, va):
    return struct.unpack("<Q", bytes(mu.mem_read(va, 8)))[0]


def command(ident):
    """A 2D command: its first dword becomes the batch's vertex count; its size moves the list on."""
    def fake(mu):
        state = mu.reg_read(X.UC_X86_REG_RCX)
        cmd = u64(mu, state)
        D.log_line(mu, f"command {ident} at {cmd:#x}, tess {u32(mu, 0x14418F0CC)}")
        D.STATE["machine"].program_write(0x14418F0CC, struct.pack("<I", u32(mu, cmd + 4)))
        D.STATE["machine"].program_write(state, struct.pack("<Q", cmd + (u32(mu, cmd) >> 16)))
    return fake


def end_tess(mu):
    D.log_line(mu, f"RB_EndTessSurface {u32(mu, 0x14418F0CC)}")
    D.STATE["machine"].program_write(0x14418F0C8, bytes(8))


def plain(name):
    return lambda mu: D.log_line(mu, name)


def lost_device(mu):
    D.log_line(mu, f"R_CheckLostDevice, in frame {u32(mu, 0x144190484)}")
    return u32(mu, ANSWERS)


def clock(mu):
    now = u32(mu, ANSWERS + 4) + 7
    D.STATE["machine"].program_write(ANSWERS + 4, struct.pack("<I", now))
    D.log_line(mu, f"Sys_Milliseconds {now}")
    return now


def sleep(m, mu):
    """Each Sleep ends one remote screen update; the last also has the front end finish, if the input says so."""
    left = u32(mu, 0x14442F450) - 1
    D.log_line(mu, f"Sleep {mu.reg_read(X.UC_X86_REG_RCX):#x}, notify {u32(mu, 0x14442F44C)}, "
                   f"remote {mu.mem_read(0x14442F44A, 1)[0]}")
    m.program_write(0x14442F450, struct.pack("<I", left))
    if not left and u32(mu, ANSWERS + 8):
        m.program_write(u64(mu, 0x14418F0F8) + 0x41A7C, struct.pack("<I", 1))


def set_event(m, mu):
    D.log_line(mu, f"SetEvent {mu.reg_read(X.UC_X86_REG_RCX):#x}, data {u64(mu, 0x14418F0F8):#x}, "
                   f"in frame {u32(mu, 0x144190484)}")
    mu.reg_write(X.UC_X86_REG_RAX, 1)


def make_query(w, answers, samples=0):
    """The event or occlusion query: Issue and GetData logged; GetData gives the answers in order (then the last)."""
    m = w.m
    stubs = m.com_stubs("IDirect3DQuery9", 8)
    w.write(QUERY + 0x100, struct.pack("<8Q", *stubs))
    w.write(QUERY, struct.pack("<QIII", QUERY + 0x100, 0, len(answers), samples) + struct.pack(f"<{len(answers)}I", *answers))

    def issue(mu):
        D.log_line(mu, f"query.Issue {mu.reg_read(X.UC_X86_REG_RDX) & 0xFFFFFFFF:#x}")
        mu.reg_write(X.UC_X86_REG_RAX, 0)

    def get_data(mu):
        out, size, flags = (mu.reg_read(r) for r in (X.UC_X86_REG_RDX, X.UC_X86_REG_R8, X.UC_X86_REG_R9))
        D.log_line(mu, f"query.GetData {'&out' if out else 'null'} {size & 0xFFFFFFFF:#x} {flags & 0xFFFFFFFF:#x}")
        i, count = u32(mu, QUERY + 8), u32(mu, QUERY + 12)
        m.program_write(QUERY + 8, struct.pack("<I", i + 1))
        answer = u32(mu, QUERY + 0x14 + 4 * min(i, count - 1))
        if answer == S_OK:
            m.program_write(out, struct.pack("<I", u32(mu, QUERY + 0x10)))
        mu.reg_write(X.UC_X86_REG_RAX, answer)
    m.on_import("IDirect3DQuery9#6", issue)
    m.on_import("IDirect3DQuery9#7", get_data)


def command_list(*commands):
    """(id, vertices left in the batch, byte count) each, then the end."""
    return b"".join(struct.pack("<HHI", i, size, verts) + bytes(size - 8) for i, verts, size in commands) + bytes(8)


NO_COMMANDS, EMPTY = None, command_list()
ONE = command_list((3, 0, 16))
SEVERAL = command_list((1, 4, 8), (25, 0, 32), (3, 0, 16), (1, 12, 24))


def frame_world(flags=3, finish=1, abort=0, views=0, index=0, pips=0, cmds=ONE, bound=1, streams=3, target=16, tess=0,
                lost=0, fence=(S_OK,), nesting=0, finishes=0, gamma=0, ignore=0, filters=0, hires=0, stop=0):
    def run(w):
        world(filters, stop, hires, flags)(w)
        objects = D.make_objects(w, 2)
        make_query(w, fence or (S_OK,))
        w.write(0x1444326B8 + 0x35C8, struct.pack("<Q", QUERY if fence else 0))
        w.write(0x1444326B8 + 0x3569, b"\1")
        w.write(0x144432668, struct.pack("<ii", 1920, 1080))
        w.write(0x144760E00, b"".join(struct.pack("<QQQII", 0, 0xC0100000 + i, 0xC0200000 + i, 640 + i, 360 + i)
                                      for i in range(16)))
        w.write(0x144190A00, bytes(i * 7 & 0xFF for i in range(0x690)))
        w.write(0x14418F0F8, struct.pack("<Q", DATA))
        w.write(0x14418F0CC, struct.pack("<I", tess))
        w.write(0x144190484, struct.pack("<I", 0))
        w.write(DATA + 0x41A30, struct.pack("<III", index, views, pips))
        w.write(DATA + 0x41A40, struct.pack("<QQ", VIEWS, CMDS if cmds is not None else 0))
        w.write(DATA + 0x41A7C, struct.pack("<ii", finish, abort))
        w.write(CMDS, cmds or b"")
        w.write(ANSWERS, struct.pack("<III", not lost, 1000, finishes))
        w.write(0x14442F450, struct.pack("<i", nesting))
        w.write(0x14442F44A, b"\0\0\5\0\0\0")
        w.write(G_STATE + 0x110, struct.pack("<QQ", D.DEVICE, objects[0] if bound else 0))
        w.write(G_STATE + 0x128, struct.pack("<IIQII", 32 * (streams & 1), 0, objects[1] * (streams & 1), 0, 0))
        w.write(G_STATE + 0x140, struct.pack("<IIQII", 0, 0, 0, 64 * (streams >> 1), 0))
        w.write(G_STATE + 0x190, bytes(i * 5 + 1 & 0xFF for i in range(0xA10)))
        w.write(G_STATE + 0xB94, struct.pack("<4I", 0x40000000, 0, 0x40000000, 0))
        w.write(G_STATE + 0xBD8, struct.pack("<i", target))
        w.write(0x144B91410, struct.pack("<Q", 0x5E7))
        w.write(0x144B913F8, struct.pack("<i", 2))
        w.write(0x144435C8C, struct.pack("<iiii", 11, 12, 13, 14))
        for i, va in enumerate((R_GAMMA, R_IGNORE, R_BLACK)):
            dvar = DVARS + 0x400 + 0x40 * i
            w.write(dvar, struct.pack("<QIBB2xI", 0, 0, 0, gamma >> i & 1, ignore if i == 1 else 0) + bytes(0x2C))
            w.write(va, struct.pack("<Q", dvar))
    return run


FRAME_FAKES = {**FAKES, "RB_EndTessSurface": end_tess, "R_CheckLostDevice": lost_device, "Sys_Milliseconds": clock,
               "RB_Draw3DInternal": lambda mu: D.log_line(mu, f"RB_Draw3DInternal {mu.reg_read(X.UC_X86_REG_RCX):#x}"),
               "RB_Draw3DCommon": plain("RB_Draw3DCommon"), "RB_Cinematic_UpdateFrame2": plain("cinematic"),
               "RB_SwapBuffers": plain("RB_SwapBuffers"), "R_SetColorMappings": plain("R_SetColorMappings"),
               **{va: command(i) for i, va in HANDLERS.items()}}
FRAME_IMPORTS = {"kernel32.dll!Sleep": (sleep, 0), "kernel32.dll!SetEvent": (set_event, 0)}
WAIT = {"R_ProcessWorkerCmdsWithTimeout": "qi"}


def frame_case(name, worlds, args=(), ret="void"):
    return {"name": name, "ret": ret, "builds": ["iw5mp_ship"], "fakes": FRAME_FAKES, "imports": FRAME_IMPORTS,
            "observe": WAIT, "inputs": [{"args": list(args), "setup": frame_world(**k)} for k in worlds]}


READY = [{"finish": 1}, {"finish": 0, "abort": 1}, {"finish": 1, "abort": 1},
         {"finish": 0, "nesting": 1, "finishes": 1}, {"finish": 0, "nesting": 3, "finishes": 1}]
EXECUTE = ([{"flags": f, **r} for f in range(4) for r in READY]
           + [{"views": v, "pips": p, "cmds": c} for v in (0, 1) for p in (0, 2) for c in (NO_COMMANDS, EMPTY, ONE, SEVERAL)]
           + [{"cmds": c, "tess": t} for c in (NO_COMMANDS, EMPTY, ONE, SEVERAL) for t in (0, 8)]
           + [{"bound": b, "streams": s, "target": t} for b in (0, 1) for s in range(4) for t in (1, 2, 16)])
FENCES = [(), (S_OK,), (DEVICELOST,), (INVALIDCALL,), (S_FALSE, S_OK)]
CASES += [
    frame_case("RB_IsFinishReady", [{"finish": f, "abort": a, "nesting": n, "finishes": e} for f in (0, 1) for a in (0, 1)
                                    for n in (0, 1, 3) for e in (0, 1)], ret="int"),
    frame_case("RB_SwapTimeout", [{"fence": f} for f in (*FENCES, (S_FALSE,))], ret="int"),
    frame_case("RB_Draw3D", [{"views": v, "index": i, **r} for v in (0, 1, 2) for i in (0, 1, 3) for r in READY]),
    frame_case("RB_CallExecuteRenderCommands", EXECUTE),
    {**frame_case("RB_EndFrame", []), "inputs": [{"args": [flags], "setup": frame_world(gamma=g, ignore=i)}
                                                 for flags in range(4) for g in range(8) for i in (0, 1, 0x7700, 0x7701)]},
    frame_case("RB_RenderCommandFrame", EXECUTE
               + [{"lost": lost, "fence": f, "flags": g} for lost in (0, 1) for f in FENCES for g in (0, 1, 3)]
               + [{"gamma": g, "ignore": i, "flags": f} for g in range(8) for i in (0, 1) for f in (1, 3)]
               + [{"gamma": 7, "finish": 0, "abort": 1}]
               + [{"views": 1, "index": i, "filters": m, "hires": h, "stop": s} for i in (0, 2) for m in (0, 1, 16, 31)
                  for h in (0, 1) for s in (0, 1)], args=[DATA]),
]


# RB_StretchRawCmd (1401ADBA0): the picture's rows into the locked surface (whose pitch is the row or longer), then the
# stretch over the command's rectangle; empty pictures, negative places, and a surface that can't be made.
RAW_PIXELS, RAW_SURFACE = D.OBJECTS + 0x4000, D.OBJECTS + 0x6000


def raw_world(cols, rows, padding, rect, result, seed):
    pixels = random.Random(seed).randbytes(max(cols, 0) * max(rows, 0) * 4 + 16)

    def run(w):
        D.make_device(w)
        D.make_objects(w, 1, result, locks={0: (RAW_SURFACE, cols * 4 + padding, 0)})
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        w.write(0x144760E00, b"".join(struct.pack("<QQQII", 0, 0xC0100000 + i, 0, 64, 64) for i in range(3)))
        w.write(RAW_PIXELS, pixels)
        w.write(RAW_SURFACE, b"\xA5" * 0x1000)
        w.write(COMMAND, struct.pack("<HH6iiQ", 11, 0x28, *rect, cols, rows, 0, RAW_PIXELS))
        w.write(COMMAND + 0x100, struct.pack("<Q", COMMAND))
    return run


CASES += [
    {"name": "RB_StretchRawCmd", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [COMMAND + 0x100], "setup": raw_world(cols, rows, padding, rect, result, cols * 100 + rows)}
                for cols, rows in ((1, 1), (16, 9), (7, 12), (0, 4), (4, 0), (-3, 2), (3, -2))
                for padding in (0, 4, 36) for rect in ((0, 0, 1280, 720), (-20, 35, 100, -7))
                for result in (0, 0x8876017C) if not result or padding == 0]},
]


# RB_SwapBuffers (1401ADD20): shown, or a tile of a high resolution shot, or the frame after one; Present's results; the
# query ring's wrap. sub_1401DDF80 is the reconstruction's own. sub_1401B00F0 and sub_1401FBB40 mark and wait.
RING, SWAP_FENCE = 0x144435AF8, 0x144435C80


def swap_buffers_world(hires, shot, present, next_fence, issued=5):
    def run(w):
        D.make_device(w)
        objects = D.make_objects(w, 40)
        # slot 3: IDirect3DSwapChain9's Present; slot 6: IDirect3DQuery9's Issue
        w.m.on_import("IDirect3DObject9#3", D._logger(w.m, "Present", 5, lambda mu: present))
        w.m.on_import("IDirect3DObject9#6", D._logger(w.m, "Issue", 1, None))
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        w.write(0x1444324F0, struct.pack("<i", hires))
        w.write(DATA, bytes([shot]))
        w.write(0x144435C30, struct.pack("<QQii", 0x77, objects[33], 640, 480))
        w.write(0x144435C24, struct.pack("<i", 0))
        w.write(0x144760E28, struct.pack("<Q", objects[34]))
        w.write(RING, struct.pack("<32Q", *objects[:32]))
        w.write(0x144435BF8, struct.pack("<I", next_fence))
        w.write(0x144435C9C, struct.pack("<i", issued))
        w.write(0x14419D150, struct.pack("<Q", 0x14419D138))
        w.write(0x14419D138, struct.pack("<ii", 777, 888))
    return run


SWAP_FAKES = {"sub_140217F30": D.logged("sub_140217F30"), "sub_1402174A0": D.logged("sub_1402174A0"),
              "sub_140217490": D.logged("sub_140217490", "", lambda mu: 0x4400 | mu.mem_read(DATA, 1)[0]),
              "sub_140217320": D.logged("sub_140217320", "qq"),
              "R_ErrorDescription": D.logged("R_ErrorDescription", "i", D.OBJECTS + 0x9000),
              "Com_Error": lambda mu: D.log_printf(mu, "Com_Error", 1)}


def fence_world(marked, waits, after):
    def run(w):
        D.make_device(w)
        objects = D.make_objects(w, 1)

        def get_data(mu):
            left = struct.unpack("<I", bytes(mu.mem_read(DATA, 4)))[0]
            D.STATE["machine"].program_write(DATA, struct.pack("<I", left - 1 if left else 0))
            return 1 if left else after
        w.m.on_import("IDirect3DObject9#6", D._logger(w.m, "Issue", 1, None))
        w.m.on_import("IDirect3DObject9#7", D._logger(w.m, "GetData ptr", 3, get_data))
        w.write(DATA, struct.pack("<I", waits))
        w.write(0x144435C48, struct.pack("<Q", objects[0]))
        w.write(0x144435C50, bytes([marked]))
    return run


CASES += [
    {"name": "RB_SwapBuffers", "ret": "void", "builds": ["iw5mp_ship"], "fakes": SWAP_FAKES,
     "imports": {"kernel32.dll!Sleep": (lambda m, mu: D.log_line(mu, f"Sleep {mu.reg_read(X.UC_X86_REG_RCX):#x}"), 0)},
     "inputs": [{"args": [], "setup": swap_buffers_world(h, s, p, n)} for h in (0, 1, 2) for s in (0, 1)
                for p in (0, 1, 0x88760868, 0x88760869, 0x88760874) for n in (0, 31, 7)]},
    {"name": "sub_1401B00F0", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [], "setup": fence_world(m, 0, 0)} for m in (0, 1)]},
    {"name": "sub_1401FBB40", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [], "setup": fence_world(m, n, a)} for m in (0, 1) for n in (0, 1, 5)
                for a in (0, 0x88760868, 0x80004005)]},
]
