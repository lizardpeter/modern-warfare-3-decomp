"""Differential comparison of the original short callback forwarding entry."""
from harness import OBJECTS

def observe_target(mu):
    return 0

CASES = [
    {"name": "sub_1401A3F50", "ret": "void",
     "fakes": {"sub_1401A3FD0": observe_target},
     "observe": {"sub_1401A3FD0": "iq"},
     "inputs": [[p] for p in (0, OBJECTS, OBJECTS+0xe0, 0x100000000, 0x143D5E678)]},
]
