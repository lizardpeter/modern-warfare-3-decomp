"""gfx_d3d/r_state_vertex.cpp: Load_BuildVertexDecl (Store 1402023E0) and sub_140202610, the zone loader's form of it.

The exe's own s_streamSourceInfo and s_streamDestInfo drive it: every (source, dest) pair alone, whole routings, and
random ones up to 16 streams, whose sources mix streams 0 and 1 so that the insertion order shows. The declaration
asset is in OBJECTS (compared); fake_d3d9 logs each declaration's elements.
"""
import random
import struct

import fake_d3d9 as D

rng = random.Random(927)
DECL = D.OBJECTS + 0x1000


def world(routing, load=1, result=0, count=None):
    count = len(routing) if count is None else count

    def run(w):
        D.make_device(w)
        D.make_objects(w, 16, result)
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        w.write(0x14442ECA0, struct.pack("<Q", w.alloc(bytes(0x10) + bytes([load]) + bytes(0x40))))
        data = b"".join(bytes(r) for r in routing).ljust(32, b"\0")
        w.write(DECL, struct.pack("<QBB6x", w.alloc(b"decl\0"), count, 0) + data + b"\xCC" * 0x80)
        w.write(DECL + 0x200, struct.pack("<Q", DECL))
    return run


ROUTINGS = [[(s, d)] for s in range(9) for d in range(14)]
ROUTINGS += [[(i, i) for i in range(n)] for n in range(1, 10)] + [[(i, i) for i in reversed(range(9))]]
ROUTINGS += [[(rng.randrange(9), rng.randrange(14)) for _ in range(rng.randrange(1, 17))] for _ in range(60)]
WORLDS = [(world(r), len(r)) for r in ROUTINGS]
WORLDS += [(world([(0, 0), (5, 5)], load=0), 2), (world([(0, 0)], count=0), 0),
           (world([(0, 0), (5, 5), (1, 3)], result=0x8876086C), 3)]

CASES = [
    {"name": "Load_BuildVertexDecl", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [DECL + 0x200], "setup": setup} for setup, _ in WORLDS]},
    {"name": "sub_140202610", "ret": "void", "builds": ["iw5mp_ship"],
     "inputs": [{"args": [DECL + 0x10, n], "setup": setup} for setup, n in WORLDS]},
]
