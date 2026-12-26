"""Store thread handoffs. Compare the state visible at each kernel call as well
as the final globals. Model wait results and suspension in the emulator only.
"""
import struct


GET, WAIT, SET, RESET, SLEEP = ("kernel32.dll!" + name for name in
                              ("GetCurrentThreadId", "WaitForSingleObject", "SetEvent", "ResetEvent", "Sleep"))
BASE = 0x144B91000
READY = 0x140568748
EVENTS = [0x328, 0x3B8, 0x3C0, 0x3C8, 0x3D0, 0x3F0, 0x400, 0x408, 0x410, 0x418]
THREADS = [0x901210, 0x342340, 0x54321]


def at_event(mu, handle):
    return (handle, *(bytes(mu.mem_read(BASE + off, size)) for off, size in
                      ((0x2BC, 20), (0x3B4, 4), (0x3F8, 4), (0x420, 8))))


def wait(mu):
    result = wait.results.pop(0) if wait.results else 0
    if wait.suspend:
        mu.mem_write(BASE + 0x2C0, struct.pack("<I", 1))
    return result


def sleep(mu):
    if any(mu.mem_read(BASE + 0x2C0, 4)):
        # The suspended path sleeps indefinitely. Observe two iterations.
        sleep.count += 1
        if sleep.count == 2:
            sleep.machine.end_call()
    else:
        # Database completion can proceed once the other owner releases.
        mu.mem_write(BASE + 0x2C8, bytes(4))
    return 0


def fixture(n=0, tid=0, frame=0, results=(), suspended=False, suspend_on_wait=False, args=()):
    def setup(w):
        for offset in EVENTS:
            w.ptr(BASE + offset, 0x1234567800000000 + offset)
        for offset, thread in zip((0x290, 0x294, 0x2A0), THREADS):
            w.u32(BASE + offset, thread)
        for offset in (0x104, 0x2BC, 0x2C8, 0x2CC, 0x3B4, 0x3F8):
            w.u32(BASE + offset, n)
        w.u32(READY, n)
        w.u32(BASE + 0x2C0, suspended)
        w.ptr(BASE + 0x420, frame)
        wait.results = list(results)
        wait.suspend = suspend_on_wait
        sleep.count = 0
        sleep.machine = w.m
        current.tid = tid
    return {"args": list(args), "setup": setup}


def current(mu):
    return current.tid


def case(name, inputs, ret="void"):
    return {"name": name if name.startswith("sub_") else "Sys_" + name, "inputs": inputs,
            "builds": ["iw5mp_ship"], "ret": ret,
            "fakes": {GET: current, SET: lambda mu: 1, RESET: lambda mu: 1, WAIT: wait, SLEEP: sleep},
            "observe": {GET: "", WAIT: (at_event, "i"), SET: (at_event,), RESET: (at_event,), SLEEP: "i"}}


VALUES = (0, 1, 2, 3, 0xffffffff, 0x7fffffff, 0x80000000)
FRAMES = (0, 1, 0x123400000000, 0x12345678ABCDEFE0)
WAITS = [fixture(results=(n,)) for n in (0, 0x102, 0x80, 0xffffffff)]
NUMERIC = [fixture(n=n, tid=t) for n in VALUES for t in (0, 0x12345678)]
SUSPEND = [fixture(suspended=True)]
CASES = [
    case("GetCpuCount", NUMERIC, "uint"),
    case("IsRendererReady2", NUMERIC, "int"),
    case("IsRendererReady", [fixture(frame=f) for f in FRAMES], "int"),
    case("RendererSleep", [fixture(frame=f) for f in FRAMES], "uint64"),
    case("WakeRenderer", [fixture(n=n, frame=f, args=[p]) for n in VALUES for f in FRAMES for p in FRAMES]),
    case("IsDatabaseReady2", NUMERIC, "int"),
    case("CheckSuspendThread", [fixture()] + SUSPEND),
    case("CheckBackendEvent", WAITS + SUSPEND, "int"),
    case("WaitBackendEvent", WAITS + SUSPEND + [fixture(results=(0x102, 0x102, 0xffffffff, 0)),
                                              fixture(results=(0x102,), suspend_on_wait=True)]),
]
CASES += [case(name, [fixture(tid=t) for t in THREADS + [0, 0xffffffff]], "bool")
          for name in ("IsMainThread", "IsRenderThread", "IsServerThread")]
CASES += [case(name, WAITS, "int") for name in ("CheckDatabase", "FinishRenderer", "IsMainThreadReady", "WaitForWorkerCmd")]
CASES += [case(name, NUMERIC) for name in (
    "RenderCompleted", "NotifyRenderer", "SetWorkerCmdEvent", "ResetWorkerCmdEvent", "ReleaseThreadOwnership",
    "sub_140288EE0", "StopRenderer", "StartRenderer", "sub_140289AD0", "InitServerEvents", "SleepServer",
    "WakeServer", "sub_140289D40", "SetServerAllowNetworkEvent", "ResetServerAllowNetworkEvent",
    "WaitAllowServerNetworkLoop", "SetServerNetworkCompletedEvent", "ResetServerNetworkCompletedEvent",
    "WaitServerNetworkCompleted", "NotifyDatabase", "StartDatabase", "WaitStartDatabase", "WaitDatabaseThread",
    "WakeDatabase", "DatabaseCompleted", "DatabaseCompleted2", "WakeDatabase2")]
