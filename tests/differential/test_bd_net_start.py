"""bdNetStartParams::bdNetStartParams (Store 140410970) against src/DW/bd_net_start.cpp.

The helpers are faked and observed: the host name lookup and UPnP configuration constructors (their addresses
inside the parameters), each NAT traversal host built from its name, appended to the hosts array and destroyed,
in order. Every field the constructor writes is compared through the parameters buffer, pre-filled so that a byte
it leaves alone shows.
"""
from unicorn import x86_const as X


def string(mu):
    mu.mem_write(mu.reg_read(X.UC_X86_REG_RCX), b"\x11" * 8)  # the temporary (the caller's stack, not compared)
    return mu.reg_read(X.UC_X86_REG_RCX)


def this(mu):
    return mu.reg_read(X.UC_X86_REG_RCX)


CASES = [
    {"name": "BdInitNetStartParams", "ret": "uint64", "builds": ["iw5mp_ship"],
     "fakes": {"BdInitGetHostByNameConfig": this, "BdInitUPnPConfig": this, "BdInitStringFromCString": string,
               "BdAppendNatTravHost": lambda mu: 0, "BdDestroyString": lambda mu: 0},
     "observe": {"BdInitGetHostByNameConfig": "q", "BdInitUPnPConfig": "q", "BdInitStringFromCString": "xs",
                 "BdAppendNatTravHost": "qx", "BdDestroyString": "x"},
     "inputs": [[fill * 0xE0] for fill in (b"\xa5", b"\x00", b"\xff")]},
]
