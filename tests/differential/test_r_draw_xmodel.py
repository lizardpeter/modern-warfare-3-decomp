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


# R_DrawXModelSkinnedUncached (1401BA2E0), with the real dynamic buffers behind it: the surface's triangles and
# vertices copied into fake buffers whose contents are compared, on each side of the vertex buffer's end.
INDEX_STATE, VERTEX_STATE = D.OBJECTS + 0x181400, D.OBJECTS + 0x181440


def uncached_world(verts, tris, vertex_used, index_used):
    surf = bytearray(S.surface(3))
    struct.pack_into("<HH", surf, 2, verts, tris)
    indices, vertices = S.rng.randbytes(tris * 6), S.rng.randbytes(verts * 0x20)

    def run(w):
        D.make_device(w)
        ib, vb = D.make_buffers(w, 2)
        struct.pack_into("<Q", surf, 0x10, w.alloc(indices))
        w.write(MODEL_SURF, bytes(surf))
        w.write(MODEL_SURF + 0x80, vertices)
        for at, state, used, total, buffer in ((0x14419D150, INDEX_STATE, index_used, 0x4000, ib),
                                               (0x14419D1A8, VERTEX_STATE, vertex_used, 0x8000, vb)):
            w.write(state, struct.pack("<iiQQ", used, total, buffer, 0))
            w.write(at, struct.pack("<Q", state))
        # an unused index buffer falls back to the pool's first
        w.write(0x14419D138, struct.pack("<iiQQ", 0, 0x4000, ib, 0))
        state = bytearray(0xBE0)
        struct.pack_into("<Q", state, 0x110, D.DEVICE)
        w.write(S.STATE, bytes(state))
        w.write(S.CONTEXT, struct.pack("<QQ", S.SOURCE, S.STATE))
    return run


CASES += [{"name": "R_DrawXModelSkinnedUncached", "ret": "void", "builds": ["iw5mp_ship"],
           "inputs": [{"args": [S.CONTEXT, MODEL_SURF, MODEL_SURF + 0x80], "setup": uncached_world(v, t, used, index)}
                      for v, t in ((1, 1), (3, 1), (24, 12), (60, 40))
                      for used in (0, 0x20, 0x8000 - v * 0x20, 0x8000 - v * 0x20 + 0x20, 0x8000) for index in (0, 0x300)]}]
