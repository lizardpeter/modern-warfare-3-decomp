"""client_mp/cl_voice.cpp: Client_SendVoiceData (Store 1400D7350) against the reconstruction.

Sys_Milliseconds and CL_WriteVoicePacket are fakes: the clock reads from a value the input sets, the send is
observed. The packets, count and last send time are the exe's globals (cl_voiceCommunication, 1411D1400), compared.
"""
import random
import struct

from harness import OBJECTS

rng = random.Random(1959)
VC = 0x1411D1400
COUNT, LAST = VC + 0xA28, VC + 0xA2C
NOW = OBJECTS + 0x10


def clock(mu):
    return struct.unpack("<I", bytes(mu.mem_read(NOW, 4)))[0]


def case(length, count, last, now):
    data = bytes(rng.randrange(256) for _ in range(max(length, 1)))

    def setup(w):
        w.write(COUNT, struct.pack("<ii", count, last))
        w.write(NOW, struct.pack("<I", now & 0xFFFFFFFF))
    return {"args": [length, data], "setup": setup}


def inputs():
    out = [case(0, 3, 0, 1000), case(-5, 3, 0, 1000),        # nothing queued
           case(40, 0, 1000, 1100), case(40, 0, 1000, 1200),  # 100 ms (kept), 200 ms (sent)
           case(40, 9, 1000, 1001),                          # the tenth packet sends
           case(256, 4, 1000, 1199), case(1, 0, 0, 0x7FFFFFFF)]
    for _ in range(30):
        out.append(case(rng.randrange(1, 257), rng.randrange(0, 10), rng.randrange(0, 5000),
                        rng.randrange(0, 6000)))
    return out


CASES = [
    {"name": "Client_SendVoiceData", "ret": "int", "builds": ["iw5mp_ship"], "inputs": inputs(),
     "fakes": {"Sys_Milliseconds": clock, "CL_WriteVoicePacket": lambda mu: 0}, "observe": {"CL_WriteVoicePacket": "i"}},
]
