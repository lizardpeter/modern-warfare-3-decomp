"""Sys_Cwd (Store 14031D6E0) against src/win32/win_shared.cpp: _getcwd's directory, terminated at 255."""
from unicorn import x86_const as X
from harness import OBJECTS

TEXTS = (b"C:\\Games\\MW3\0", b"x" * 300)


def getcwd(m, mu):
    assert mu.reg_read(X.UC_X86_REG_RDX) == 255
    text = TEXTS[mu.mem_read(OBJECTS, 1)[0]]
    m.program_write(mu.reg_read(X.UC_X86_REG_RCX), text[:255])
    mu.reg_write(X.UC_X86_REG_RAX, mu.reg_read(X.UC_X86_REG_RCX))


def which(i):
    return {"args": [], "setup": lambda w: w.write(OBJECTS, bytes([i]))}


CASES = [
    {"name": "Sys_Cwd", "ret": "uint64", "builds": ["iw5mp_ship"],
     "imports": {"api-ms-win-crt-stdio-l1-1-0.dll!_getcwd": (getcwd, 0)},
     "inputs": [which(0), which(1)]},
]
