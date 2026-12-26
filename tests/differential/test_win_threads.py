"""The temporary priority is restored only if it was below normal on entry."""
import struct

from harness import OBJECTS

HANDLE = 0xfffffffffffffffe
PRIORITY = OBJECTS + 0x80
LEVELS = (-15, -2, -1, 0, 1, 2, 15, 0x7fffffff)
GET, QUERY, SET, SLEEP = ("kernel32.dll!" + api for api in
                          ("GetCurrentThread", "GetThreadPriority", "SetThreadPriority", "Sleep"))
FAKES = {GET: lambda mu: HANDLE, QUERY: lambda mu: struct.unpack("<i", mu.mem_read(PRIORITY, 4))[0],
         SET: lambda mu: 1, SLEEP: lambda mu: 0}
OBSERVE = {GET: "", QUERY: "q", SET: "qi", SLEEP: "i"}

CASES = [
    {"name": name, "ret": "void", "inputs": inputs, "fakes": FAKES, "observe": OBSERVE, "builds": ["iw5mp_ship"]}
    for name, inputs in [
        ("Sys_TempPriorityAtLeastNormalBegin",
         [{"args": [b"\xab" * 24], "setup": lambda w, p=p: w.u32(PRIORITY, p)} for p in LEVELS]),
        ("Sys_TempPriorityAtLeastNormalEnd",
         [[struct.pack("<Qi4s", h, p, b"tail")] for p in LEVELS for h in (0x123456789, HANDLE)]),
        ("Sys_Sleep", [[ms] for ms in (0, 1, 16, 1000, 0x7fffffff, -1)]),
    ]
]
