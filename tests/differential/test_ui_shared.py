"""ui/ui_shared.cpp: UI_ReplaceDirective (Store 1402F2B10).

ProcessStringDirective is a logged fake that expands a directive to "<" + the text upper-cased + ">" (cut to the result
buffer); I_strncpyz is the exe's own. The destination is passed with 16 guard bytes past its size, so a write past
destSize shows. Inputs: plain text, one and several directives, an empty one, an unterminated one, a second "[{" inside
one, lone brackets and braces, expansions longer than the room left, destination sizes from 1 to 256, and directives
up to 255 characters (the original's buffer holds 256 with its terminator: longer ones overflow it, B0030, and are
the enhanced build's check, tests/enhanced/test_directives.py).
"""
import random

from unicorn import x86_const as X

rng = random.Random(7212)
GUARD = b"\xAB" * 16


def process(mu):
    directive = bytearray()
    a = mu.reg_read(X.UC_X86_REG_RDX)
    while True:
        b = bytes(mu.mem_read(a, 1))[0]
        if not b:
            break
        directive.append(b)
        a += 1
    size = mu.reg_read(X.UC_X86_REG_R9) & 0xFFFFFFFF
    text = (b"<" + bytes(directive).upper() + b">")[:size - 1] + b"\0"
    mu.mem_write(mu.reg_read(X.UC_X86_REG_R8), text)
    return None


def case(src, size):
    return {"args": [0, src + b"\0", bytearray(b"\xCD" * size + GUARD), size]}


def inputs():
    texts = [b"", b"plain text", b"Press [{+attack}] to fire", b"[{+a}][{+b}] and [{+c}]", b"[{}]", b"a[{}]b",
             b"open [{+use", b"[{a[{b}]c", b"[ { } ] [x] {y} }] [{", b"}][{x}]", b"[{" + b"k" * 255 + b"}]",
             b"[{" + b"q" * 120 + b"}] tail", b"x" * 300, b"[{z}]" * 40, b"\x7f[{\x01\xff}]\x80"]
    out = []
    for t in texts:
        for size in (1, 2, 5, 16, 64, 256):
            out.append(case(t, size))
    for _ in range(150):
        parts = []
        for _ in range(rng.randrange(0, 8)):
            kind = rng.randrange(4)
            if kind == 0:
                parts.append(bytes(rng.choice(b"abcXYZ []{}+") for _ in range(rng.randrange(0, 12))))
            elif kind == 1:
                parts.append(b"[{" + bytes(rng.choice(b"+abcdef_") for _ in range(rng.randrange(0, 40))) + b"}]")
            elif kind == 2:
                parts.append(b"[{")
            else:
                parts.append(b"}]")
        out.append(case(b"".join(parts), rng.choice([1, 3, 8, 32, 100, 256])))
    return out


CASES = [
    {"name": "UI_ReplaceDirective", "ret": "void", "builds": ["iw5mp_ship"], "inputs": inputs(),
     "fakes": {"ProcessStringDirective": process},
     "observe": {"ProcessStringDirective": "isxi"}},
]
