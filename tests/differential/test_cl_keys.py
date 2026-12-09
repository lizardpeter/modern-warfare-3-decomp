"""client/cl_keys.cpp: Key_StringToKeynum (Store 1400AFAC0) on every single byte, hex forms and names.

Single bytes from 0x80 up come back negative (B0022); the enhanced build's test shows the fix.
"""
import random
import struct

from harness import OBJECTS

rng = random.Random(1999)
NAMES = [b"TAB", b"enter", b"Escape", b"MOUSE1", b"mwheelup", b"F12", b"KP_ENTER", b"SEMICOLON", b"PGDN",
         b"BUTTON_A", b"DPAD_UP", b"249", b"252", b"nosuchkey", b"", b"0x", b"0x1", b"0x123"]


def text(s):
    def run(w):
        w.write(OBJECTS, s + b"\0")
    return {"args": [OBJECTS], "setup": run}


def inputs():
    out = [{"args": [0]}]
    out += [text(bytes([b])) for b in range(1, 256)]
    hexes = [b"0x" + bytes([a, b]) for a in b"09afAFgx-\x80" for b in b"09afAFgz\x80"]
    out += [text(h) for h in hexes]
    out += [text(n) for n in NAMES]
    for _ in range(30):
        out.append(text(bytes(rng.randrange(1, 256) for _ in range(rng.randrange(2, 6)))))
    return out


CASES = [
    {"name": "Key_StringToKeynum", "ret": "int", "builds": ["iw5mp_ship"], "inputs": inputs()},
]
