"""Store frame handoff and remote screen updates, without a live device or threads.

Drive the two renderer acknowledgements at selected Sys_Sleep calls. Each sleep
records the nesting depth, notification and sleep counter at that instant. Frame
fixtures check both deferred worker submission and synchronous back-end call order.
"""
import struct

from harness import SCRATCH

CASES = []
FRAME = 0x144440C00
STRIDE = 0x18AD80
LIST = 0x144760D00
PAYLOAD = FRAME + 0x10000
FRONT = 0x144440B80
OWNED, STARTED, REMOTE = 0x14442F448, 0x14442F449, 0x14442F44A
NOTIFY, NESTING = 0x14442F44C, 0x14442F450
COUNTER = 0x14132F8A4
STATE = SCRATCH + 0x100
CACHE = SCRATCH + 0x300
DVAR = SCRATCH + 0x400


def case(name, inputs, ret="void", hooks=None):
    hooks = hooks or {}
    CASES.append(dict(name=name, inputs=list(inputs), ret=ret, builds=["iw5mp_ship"],
                      fakes={name: fn for name, (sig, fn) in hooks.items()},
                      observe={name: sig for name, (sig, fn) in hooks.items()}))


def u32(mu, addr):
    return struct.unpack("<I", mu.mem_read(addr, 4))[0]


def flag(index):
    return lambda mu: u32(mu, STATE + 4 * index)


def scenario(args=(), main=1, render=0, started=1, owned=0, nesting=0, notify=0, delay=1,
             db=1, remote=0, suppressed=0, smp=1, allowed=1, backend=0, device=1,
             used=0, current=1, index=0, room=8, present=3):
    def setup(w):
        w.write(STATE, struct.pack("<7I", main, render, db, device, delay, 0, 0))
        w.u8(STARTED, started)
        w.u8(OWNED, owned)
        w.u8(REMOTE, remote)
        w.u32(NESTING, nesting)
        w.u32(NOTIFY, notify)
        w.u32(COUNTER, 7)
        w.u8(0x144435C20, suppressed)
        w.ptr(0x14442ED58, DVAR)
        w.u8(DVAR + 16, smp)
        w.ptr(0x144AC5840, DVAR + 32)
        w.u8(DVAR + 48, allowed)
        w.ptr(FRONT, FRAME if current else 0)
        w.u32(0x144440BA0, db)
        w.u32(0x144440B94, index)
        w.write(0x1444325F8, struct.pack("<ii", 3, 1))
        w.ptr(FRAME + 0x419C0, CACHE)
        w.u32(CACHE, used)
        w.write(FRAME + 0x41A68, struct.pack("<iiiiiii", 3, backend, 0, 0, 0, 0, 0))
        w.ptr(0x144440B98, LIST)
        w.u32(0x144440B8C, 12 + room)
        for i in range(2):
            active = present & (1 << i)
            p = FRAME + STRIDE * i
            w.ptr(p + 0x41A28, LIST + 24 * i if active else 0)
            w.ptr(p + 0x419D0, 0x123456789 + 32 * i if active else 0)
            w.u32(p + 0x419D8, 123 + i)
            w.write(LIST + 24 * i, struct.pack("<QiiQ", PAYLOAD + i * 256, 12, 4, PAYLOAD))
    return {"args": list(args), "setup": setup}


def no_result(mu):
    pass


def allocate(mu):
    turn = u32(mu, STATE + 24)
    mu.mem_write(STATE + 24, struct.pack("<I", turn + 1))
    return 0x112233440 + (turn * 0x480000) if flag(3)(mu) else 0


case("R_InitRenderCommands", [scenario(device=d) for d in (0, 1)], hooks={
    "GenerateLightGridBasisDirs": ("", no_result), "R_InitModelLightingGlobals": ("", no_result),
    "R_AllocGlobalVariable": ("is", allocate), "R_InitSceneBuffers": ("", no_result), "sub_1401E8DE0": ("", no_result)})
case("sub_1401F54B0", (scenario(present=i) for i in range(4)), hooks={
    "sub_1401EA590": ("", no_result), "sub_14030D600": ("q", no_result), "sub_1401CEE50": ("", no_result)})
case("R_InitTempSkinBuf", [scenario(device=d) for d in (0, 1)], hooks={"sub_14030D610": ("qs", allocate)})
case("R_ShutdownTempSkinBuf", (scenario(present=i) for i in range(4)), hooks={"sub_14030D600": ("q", no_result)})
case("R_InitRenderThread", [scenario(device=d) for d in (0, 1)], hooks={
    "Sys_SpawnRenderThread": ("q", flag(3)), "Com_Error": ("is", no_result)})

OWNERSHIP = {"Sys_IsRenderThread": ("", flag(1)), "sub_140288EE0": ("", no_result),
             "Sys_ReleaseThreadOwnership": ("", no_result)}
for function in ("sub_1401F5560", "R_ReleaseThreadOwnership"):
    case(function, (scenario(render=r, started=s, owned=o) for r in (0, 1) for s in (0, 1) for o in (0, 1)),
         hooks=OWNERSHIP)

WAKE = {"R_ProcessWorkerCmdsWithTimeout": ("qi", no_result), "Sys_WakeRenderer": ("q", no_result)}
case("R_IssueRenderCommandsBegin",
     (scenario([mode], db=db, remote=remote, suppressed=skip, smp=smp, allowed=allowed)
      for mode in (0, 1, 2, 3, 0xFFFFFFFF) for db in (0, 1) for remote in (0, 1)
      for skip in (0, 1) for smp in (0, 1) for allowed in (0, 1)),
     hooks={**WAKE, "Sys_IsDatabaseReady2": ("", flag(2)), "sub_1401DF650": ("", no_result)})
case("R_IssueRenderCommandsEnd",
     (scenario(main=main, render=1-main, db=db, backend=backend, owned=owned, device=device, suppressed=skip, used=used)
      for main in (0, 1) for db in (0, 1) for backend in (0, 1) for owned in (0, 1) for device in (0, 1)
      for skip in (0, 1) for used in (0x40FFFF, 0x410000, 0xFFFFFFFF)),
     hooks={**WAKE, **OWNERSHIP, "Sys_IsMainThread": ("", flag(0)), "R_UpdateActiveWorkerThreads": ("", no_result),
            "sub_1401E8DE0": ("", no_result), "R_CheckLostDevice": ("", flag(3)),
            "RB_BeginFrame": ("q", no_result), "RB_Draw3D": ("", no_result), "RB_CallExecuteRenderCommands": ("", no_result),
            "RB_EndFrame": ("i", no_result)})
for function in ("R_IssueRenderCommandsShadow", "R_IssueRenderCommandsOpaque", "R_BeginSharedCmdList"):
    case(function, [scenario()])
case("R_PreAbortRenderCommands", [scenario(current=c) for c in (0, 1)])
case("sub_1401F3630", [scenario()], hooks={"sub_1401E8DE0": ("", no_result)})
case("R_EndFrame", (scenario(index=i, room=r) for i in (0, 1, 2) for r in (3, 4, 256)))


class Renderer:
    """Inject both acknowledgement events after deterministic sleep counts."""
    def with_sleep(self, state):
        def configure(w):
            state["setup"](w)
            self.machine = w.m
            self.turn = 0
        return dict(state, setup=configure)

    def acknowledge(self, mu):
        # Capture phase state before the other thread signals us. This also
        # distinguishes moving a counter update to the other side of Sleep.
        self.machine.observed.append(("sleep", *(u32(mu, a) for a in (NESTING, NOTIFY, COUNTER))))
        self.turn += 1
        if self.turn > 16:
            raise AssertionError("renderer did not finish its acknowledgement loop")
        if self.turn % u32(mu, STATE + 16) == 0:
            self.machine.program_write(NOTIFY, struct.pack("<I", 1))


renderer = Renderer()
REMOTE_HOOKS = {"Sys_IsMainThread": ("", flag(0)), "Sys_NotifyRenderer": ("", no_result),
                "Sys_ReleaseThreadOwnership": ("", no_result)}
case("R_BeginRemoteScreenUpdate",
     (scenario(main=m, started=s, owned=o, nesting=n) for m in (0, 1) for s in (0, 1)
      for o in (0, 1) for n in (0, 1, 5)), hooks=REMOTE_HOOKS)
case("R_PushRemoteScreenUpdate",
     (scenario([depth], main=m, started=s, owned=o, nesting=n) for m in (0, 1) for s in (0, 1)
      for o in (0, 1) for n in (0, 2) for depth in (0, 1, 4)), hooks=REMOTE_HOOKS)
for function in ("R_EndRemoteScreenUpdate", "R_PopRemoteScreenUpdate"):
    inputs = [renderer.with_sleep(scenario(nesting=n, notify=notify, delay=delay)) for n in (0, 1, 2, 5)
              for notify in (0, 1) for delay in (1, 3)]
    if function == "R_EndRemoteScreenUpdate":
        inputs += [scenario(main=0, nesting=1), scenario(started=0, nesting=2)]
    case(function, inputs, "int" if function == "R_PopRemoteScreenUpdate" else "void",
         hooks={**REMOTE_HOOKS, "Sys_Sleep": ("i", renderer.acknowledge)})
