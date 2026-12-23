"""gfx_d3d/r_draw_xmodel.cpp: R_DrawXModelSkinnedModelSurf (Store 1401BA1F0), a skinned surface drawn from the frame's
skinned vertex cache or, without a place in it, from memory (R_DrawXModelSkinnedUncached, a logging fake).
"""
import struct

import fake_d3d9 as D
import test_r_draw_staticmodel as S
from unicorn import x86_const as UX

MODEL_SURF = D.OBJECTS + 0x181300


def uncached(mu):
    context = bytes(mu.mem_read(mu.reg_read(UX.UC_X86_REG_RCX), 16)).hex()
    D.log_line(mu, f"uncached {context} {mu.reg_read(UX.UC_X86_REG_RDX):#x} {mu.reg_read(UX.UC_X86_REG_R8):#x}")


def world(offset):
    base, _ = S.draw_world(True)
    surf = S.surface(S.rng.randrange(33))

    def run(w):
        base(w)
        w.write(MODEL_SURF + 0x40, surf)
        w.write(MODEL_SURF, struct.pack("<i28xQQ", offset, MODEL_SURF + 0x40, 0x7E57DA7A))
    return run


CASES = [{"name": "R_DrawXModelSkinnedModelSurf", "ret": "void", "builds": ["iw5mp_ship"],
          "fakes": {"R_DrawXModelSkinnedUncached": uncached},
          "inputs": [{"args": [S.CONTEXT, MODEL_SURF], "setup": world(offset)}
                     for offset in (0, 0x20, 0x47FFE0, 0x7FFFFFFF, -1, -0x80000000) for _ in range(4)]}]
