"""client_mp/partyclient.cpp: PartyClient_PreParsePartyState (Store 1400DB5E0).

MSG_ReadLong and MSG_ReadBits are fakes that return the case's time, part and packet count (the first read also gives
the message its data, a buffer allocated in setup, and its size). The party state is passed as a 0x24B0-byte buffer
with 64 guard bytes after it. Parts 0..6 only: part 7 writes past the structure in the original (B0032) and is the
enhanced build's check, tests/enhanced/test_party_state.py.
"""
import random
import struct

from unicorn import x86_const as X

rng = random.Random(4517)
STATE_SIZE = 0x1A8 + 7 * 0x4EE
GUARD = b"\xEE" * 64
STATE = {}


def read_long(mu):
    msg = mu.reg_read(X.UC_X86_REG_RCX)
    mu.mem_write(msg + 8, struct.pack("<Q", STATE["data"]))
    mu.mem_write(msg + 0x1C, struct.pack("<i", STATE["cursize"]))
    STATE["bits"] = list(STATE["fields"])
    return STATE["time"] & 0xFFFFFFFF


def read_bits(mu):
    return STATE["bits"].pop(0)


def msg_bytes(cursize):
    return struct.pack("<ii", 0, 1) + b"\0" * 16 + struct.pack("<iiiiiii", 0x700, cursize, 0, 12, 3, 77, 1) + b"\0" * 4


def case(part, count, time, cursize, payload_seed):
    payload = bytes(random.Random(payload_seed).randrange(256) for _ in range(max(cursize, 1) + 64))

    def run(w):
        STATE.update(time=time, fields=[part, count], cursize=cursize, data=w.alloc(payload))
    state = bytearray(bytes(random.Random(payload_seed + 1).randrange(256) for _ in range(STATE_SIZE)) + GUARD)
    return {"args": [state, msg_bytes(cursize)], "setup": run}


def inputs():
    out = []
    for part in range(7):
        for cursize in (0, 1, 100, 0x4ED, 0x4EE, 0x4EF, 0x700):
            out.append(case(part, rng.randrange(8), rng.randrange(-2 ** 31, 2 ** 31), cursize, rng.randrange(10 ** 6)))
    return out


CASES = [
    {"name": "PartyClient_PreParsePartyState", "ret": "void", "builds": ["iw5mp_ship"], "inputs": inputs(),
     "fakes": {"MSG_ReadLong": read_long, "MSG_ReadBits": read_bits},
     "observe": {"MSG_ReadBits": "xi"}},
]
