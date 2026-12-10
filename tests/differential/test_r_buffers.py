"""gfx_d3d/r_buffers.cpp: R_AllocDynamicVertexBuffer (Store 1401C1F60), sub_1401C1FE0 (1401C1FE0) and
R_AllocStaticVertexBuffer (1401C2070), against fake_d3d9's device and buffers.

r_loadForRenderer on and off; creation succeeding or failing; the lock succeeding or failing. va,
R_ErrorDescription and Sys_DirectXFatalError are logging fakes (the real fatal error doesn't return; the fake does,
which shows what each function does after it). The out-parameter is in OBJECTS, so the buffer handed back is compared.
"""
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

OUT = D.OBJECTS + 0x1000
MESSAGE = D.OBJECTS + 0x1100
DESCRIPTION = D.OBJECTS + 0x1200


def fake_va(mu):
    fmt = bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RCX), 96)).split(b"\0")[0].decode()
    D.log_line(mu, f"va {fmt!r} {mu.reg_read(X.UC_X86_REG_RDX):#x} {mu.reg_read(X.UC_X86_REG_R8):#x}")
    return MESSAGE


def fake_description(mu):
    D.log_line(mu, f"R_ErrorDescription {mu.reg_read(X.UC_X86_REG_RCX) & 0xFFFFFFFF:#x}")
    return DESCRIPTION


def fake_fatal(mu):
    D.log_line(mu, f"Sys_DirectXFatalError {mu.reg_read(X.UC_X86_REG_RCX):#x}")


FAKES = {"va": fake_va, "R_ErrorDescription": fake_description, "Sys_DirectXFatalError": fake_fatal}


def world(load, create_result, lock_result):
    def run(w):
        D.make_device(w)
        D.make_buffers(w, 2, lock_result, create_result)
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        w.write(0x14442ECA0, struct.pack("<Q", w.alloc(bytes(0x10) + bytes([load]) + bytes(0x40))))
        w.write(OUT, struct.pack("<Q", 0xBAD0BAD0))
    return run


INPUTS = [{"args": [OUT, size], "setup": world(load, create, lock)}
          for load in (0, 1) for create in (0, 0x8007000E) for lock in (0, 0x8876086C) for size in (0x10, 0x4000)]

CASES = [{"name": name, "ret": "uint64", "builds": ["iw5mp_ship"], "fakes": FAKES, "inputs": INPUTS}
         for name in ("R_AllocDynamicVertexBuffer", "sub_1401C1FE0", "R_AllocStaticVertexBuffer")]
