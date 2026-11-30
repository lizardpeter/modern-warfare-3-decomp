"""qcommon/common.cpp: Com_InitDvars (Store 14026CCB0) against the reconstruction.

The Dvar_Register* functions are fakes returning a distinct dvar pointer each (so the globals both runs store are
compared) and observed (name, value, range, flags, description, in order). Sys_GetCpuCount returns the count the
input picks.
"""
import struct

from harness import OBJECTS

COUNTER = OBJECTS + 0x10
CPUS = OBJECTS + 0x18
DVARS = OBJECTS + 0x1000


def next_dvar(mu):
    n = struct.unpack("<I", bytes(mu.mem_read(COUNTER, 4)))[0]
    mu.mem_write(COUNTER, struct.pack("<I", n + 1))
    return DVARS + 0x20 * n


def cpus(mu):
    return struct.unpack("<I", bytes(mu.mem_read(CPUS, 4)))[0]


def with_cpus(n):
    return {"args": [], "setup": lambda w: w.write(CPUS, struct.pack("<I", n))}


REGISTER = ["Dvar_RegisterInt", "Dvar_RegisterBool", "Dvar_RegisterFloat", "Dvar_RegisterString", "Dvar_RegisterEnum"]

CASES = [
    {"name": "Com_InitDvars", "ret": "void", "builds": ["iw5mp_ship"],
     "fakes": dict({name: next_dvar for name in REGISTER}, Sys_GetCpuCount=cpus, PartyHost_InitDvars=lambda mu: 0),
     # flags are unsigned short (w)
     "observe": {"Dvar_RegisterInt": "siiiws", "Dvar_RegisterBool": "sbws", "Dvar_RegisterFloat": "sfffws",
                 "Dvar_RegisterString": "ssws", "Dvar_RegisterEnum": "sqiws", "PartyHost_InitDvars": ""},
     "inputs": [with_cpus(1), with_cpus(2), with_cpus(16)]},
]
