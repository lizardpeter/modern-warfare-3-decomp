"""database/db_registry.cpp: the zones' graphics buffer lookups (Store 14010C4C0, 14010C4E0, 14010C500, 14010C6D0).

g_zones (1418FAE70, 0x108-byte entries) gets distinct buffers and bases per zone; positions in zone memory are
offsets from those bases, including negative ones and ones that wrap 32 bits. Outputs go to OBJECTS.
"""
import random
import struct

from harness import OBJECTS

rng = random.Random(1418)
ZONES = 0x1418FAE70
OUT = OBJECTS + 0x1000


def zones_setup(w):
    table = bytearray(0x108 * 33)
    for z in range(33):
        struct.pack_into("<i", table, 0x108 * z + 0x60, 0x10000000 + 0x100000 * z)
        struct.pack_into("<Q", table, 0x108 * z + 0x70, 0x20000000 + 0x100000 * z)
        struct.pack_into("<QQ", table, 0x108 * z + 0xA0, 0xB0000000 + z, 0x10000000 + z)
    w.write(ZONES, bytes(table))


def offsets():
    return [0, 2, 0x1000, -2, -0x1000, 0x7FFFFFFE, rng.randrange(1 << 20) * 2, rng.randrange(-(1 << 20), 1 << 20)]


CASES = [
    {"name": "sub_14010C4C0", "ret": "uint64", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [z, (0x20000000 + 0x100000 * z + d) & 0xFFFFFFFF], "setup": zones_setup}
                for z in (0, 1, 32) for d in offsets()]},
    {"name": "DB_GetIndexBuffer", "ret": "uint64", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [z], "setup": zones_setup} for z in range(33)]},
    {"name": "DB_GetIndexBufferAndBase", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [z, (0x20000000 + 0x100000 * z + d) & 0xFFFFFFFFFFFFFFFF, OUT, OUT + 8], "setup": zones_setup}
                for z in (0, 5, 32) for d in offsets()]},
    {"name": "DB_GetVertexBufferAndOffset", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [z, (0x10000000 + 0x100000 * z + d) & 0xFFFFFFFF, OUT, OUT + 8], "setup": zones_setup}
                for z in (0, 5, 32) for d in offsets()]},
]
