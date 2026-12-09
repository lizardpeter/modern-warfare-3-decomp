"""Faithful original connection control-flow and cleanup comparison."""
import struct
from harness import OBJECTS
from unicorn import x86_const as X

STATE = 0x1448DA8F4
REASON = 0x140560F5C
START = 0x1448DB488
MODE = 0x144AC55F8
DVAR = OBJECTS + 0x100
FIX = OBJECTS + 0x600
SPECS = [
    ("sub_1400B4EF0", ""), ("sub_14026D800", ""), ("sub_1400D75F0", ""),
    ("Sys_Milliseconds", ""), ("sub_140338740", "i"), ("sub_14027D960", ""),
    ("dwGetLogOnStatus", "i"), ("sub_14011B110", "i"), ("sub_1400D7440", ""),
    ("sub_14011AE30", "i"), ("sub_140054890", ""), ("sub_1400D74F0", ""),
]
ACTIONS = {
    "sub_140315DE0": "qs", "sub_140114650": "b", "sub_14011C0A0": "i",
    "sub_1402F2C50": "i", "sub_1402E4A30": "", "sub_140315310": "qi",
    "sub_1400ED0F0": "q", "sub_14025E800": "is", "sub_1400E19D0": "q",
    "sub_140276C00": "ii", "sub_14027B680": "i", "sub_140274490": "i",
    "sub_14001DC20": "i", "sub_14020E3C0": "i", "sub_140113E00": "i",
    "sub_1403F3A10": "q", "sub_14011C070": "i", "Com_Error": "is",
}

def constant(i):
    return lambda mu: struct.unpack("<Q", mu.mem_read(FIX + i*8, 8))[0]

def setup(state=2, mode=0, elapsed=0, enabled=1, mode_ok=1,
          gate=0, status=0, wait=0, logon=0, lobby=0, migration=0,
          service=0, selector=0, start=0x12340000):
    def init(w):
        w.u32(STATE, state)
        w.u32(REASON, 7)
        w.u32(START, start)
        w.u64(MODE, DVAR)
        w.u8(DVAR + 0x10, mode)
        w.u64(0x144AC5830, OBJECTS + 0x200)
        w.u64(0x148A80490, OBJECTS + 0x300)
        w.u8(0x1448DB475, 0x83)
        w.u8(0x1448DB474, 0x84)
        w.u32(0x148A8BFE8, 0x12345678)
        w.u8(0x14A706B22, selector)
        values = [enabled, mode_ok, gate, (start + elapsed) & 0xffffffff,
                  status, wait, logon, lobby, migration, service, 4, OBJECTS + 0x400]
        w.write(FIX, struct.pack("<12Q", *values))
    return init

inputs = []
def add(**kw):
    inputs.append({"args": [], "setup": setup(**kw)})
for state in (0, 1, 2, 3, 0xffffffff):
    for mode in (0, 1):
        add(state=state, mode=mode, logon=1)
add(enabled=0)
add(mode=1, mode_ok=0)
add(mode=0, gate=1)
for elapsed in (-1, 1500, 1501, 60000, 60001):
    for status in (0, 1):
        for wait in (0, 1):
            add(elapsed=elapsed, status=status, wait=wait)
for mode in (0, 1):
    for migration in (0, 1):
        for service in (0, OBJECTS+0x500):
            for selector in (0, 1):
                add(mode=mode, elapsed=60001, status=1, lobby=3,
                    migration=migration, service=service, selector=selector)
for lobby in (0, 1, 2, 3, 4):
    for elapsed in (0, 60001):
        add(lobby=lobby, elapsed=elapsed, status=1)
add(start=0xfffffff0, elapsed=32, status=1)

def submit(mu):
    return struct.unpack("<I", mu.mem_read(FIX, 4))[0]

def wrapper_setup(previous, result):
    def init(w):
        w.u32(STATE, previous)
        w.u32(FIX, result)
    return init

CASES = [
    {"name": "sub_1403390D0", "ret": "uint",
     "fakes": {"sub_1401A4DC0": submit}, "observe": {"sub_1401A4DC0": "i"},
     "inputs": [{"args": [c], "setup": wrapper_setup(s, v)}
                for c in (0, 1, 7) for s in (0, 1, 2) for v in (0, 1, 0x81)]},
    {"name": "sub_1402202B0", "ret": "int",
     "fakes": dict({name: constant(i) for i, (name, _) in enumerate(SPECS)},
                   **{name: (lambda mu: 0) for name in ACTIONS}),
     "observe": dict(SPECS, **ACTIONS),
     "inputs": inputs},
]
