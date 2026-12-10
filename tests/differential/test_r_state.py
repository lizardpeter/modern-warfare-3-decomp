"""gfx_d3d/r_state.cpp: R_HW_SetFrontStencilOp (Store 140200090), R_HW_SetBackStencilOp (1401FFEC0) and sub_140200340,
the device's render states from a material's two state words.

The device is fake_d3d9's: every call it gets is logged with its arguments and compared. R_ForceSetPolygonOffset is a
logged fake (its dvars and the slope-scale flag are its own test's business). Inputs: every stencil op triple, and for
the state words every field at its edges (blend off and on, each blend factor and op, cull, fill, sRGB, depth test,
one- and two-sided stencil with each op and function) plus random words.
"""
import random

import fake_d3d9 as D

rng = random.Random(9131)


def setup(w):
    D.make_device(w)


def stencil_inputs():
    return [{"args": [D.DEVICE, a, b, c], "setup": setup} for a in range(8) for b in (0, 3, 7) for c in (0, 5, 7)]


def bits_case(b0, b1):
    return {"args": [D.DEVICE, (b0 & 0xFFFFFFFF).to_bytes(4, "little") + (b1 & 0xFFFFFFFF).to_bytes(4, "little")],
            "setup": setup}


def state_inputs():
    out = [bits_case(0, 0), bits_case(0xFFFFFFFF, 0xFFFFFFFF)]
    for blend in range(1, 8):
        out.append(bits_case(blend << 8 | rng.randrange(1 << 8) | rng.randrange(16) << 16 | rng.randrange(16) << 20
                             | rng.randrange(6) << 24, 0))
    for shift, width in ((0, 4), (4, 4), (11, 1), (14, 2), (27, 1), (28, 1), (30, 1), (31, 1)):
        for v in range(1 << width):
            out.append(bits_case(0x300 | v << shift, 0))
    for v in range(1 << 8):
        out.append(bits_case(0, v))
    for two_sided in (0, 0x80):
        for _ in range(40):
            out.append(bits_case(rng.randrange(1 << 32), (rng.randrange(1 << 32) & ~0x80) | two_sided))
    return out


CASES = [
    {"name": "R_HW_SetFrontStencilOp", "ret": "void", "builds": ["iw5mp_ship"], "inputs": stencil_inputs()},
    {"name": "R_HW_SetBackStencilOp", "ret": "void", "builds": ["iw5mp_ship"], "inputs": stencil_inputs()},
    {"name": "sub_140200340", "ret": "void", "builds": ["iw5mp_ship"], "inputs": state_inputs(),
     "fakes": {"R_ForceSetPolygonOffset": lambda mu: None},
     "observe": {"R_ForceSetPolygonOffset": "xi"}},
]
