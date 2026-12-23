"""gfx_d3d/rb_sky.cpp: RB_CalcSunSpriteSamples (Store 1401B72B0).

The occlusion query answers its GetData calls from a list: ready at once, after some S_FALSE answers (each followed
by a Sleep), or a failure. R_ClearScreen, R_Set2D and RB_DrawStretchPic are the exe's own in both runs, so the clear,
the 2D matrices and the square's vertices are compared; RB_EndTessSurface logs the batch it would draw.
"""
import struct

from unicorn import x86_const as X

import fake_d3d9 as D
from test_rb_backend import DEVICELOST, G_SOURCE, G_STATE, QUERY, S_FALSE, S_OK, end_tess, make_query

MATERIAL = D.OBJECTS + 0x3000


def sleep(m, mu):
    D.log_line(mu, f"Sleep {mu.reg_read(X.UC_X86_REG_RCX):#x}")


def world(query, answers, samples, tess, mode, version):
    def run(w):
        D.make_device(w)
        make_query(w, answers, samples)
        w.write(0x1441905C0, struct.pack("<QQQ", 0, QUERY if query else 0, 0xBAD))
        w.write(0x1444326C0, struct.pack("<Q", D.DEVICE))
        w.write(G_STATE + 0x110, struct.pack("<Q", D.DEVICE))
        w.write(0x14418F0C8, struct.pack("<II", tess // 4 * 6, tess))
        w.write(G_SOURCE + 0x17C0, struct.pack("<i", mode))
        w.write(G_SOURCE + 0x180C, struct.pack("<iii", 1, 1920, 1080))
        w.write(G_SOURCE + 0x1690, struct.pack("<H", version))
        w.write(0x144431AE8, struct.pack("<Q", MATERIAL))
        w.write(MATERIAL + 0x60, struct.pack("<Q", MATERIAL + 0x100))   # the technique set
        w.write(MATERIAL + 0x110, struct.pack("<Q", MATERIAL + 0x200))  # its remapped set
        w.write(MATERIAL + 0x200, struct.pack("<16Q", *(0xC0300000 + i for i in range(16))))
    return run


CASES = [{"name": "RB_CalcSunSpriteSamples", "ret": "uint", "builds": ["iw5mp_ship"],
          "fakes": {"RB_EndTessSurface": end_tess}, "imports": {"kernel32.dll!Sleep": (sleep, 0)},
          "inputs": [{"args": [], "setup": world(query, answers, samples, tess, mode, version)}
                     for query, answers, samples in ((0, (S_OK,), 5), (1, (S_OK,), 256), (1, (S_OK,), 0),
                                                     (1, (S_FALSE, S_OK), 1024), (1, (S_FALSE,) * 4 + (S_OK,), 512),
                                                     (1, (DEVICELOST,), 7), (1, (S_FALSE, DEVICELOST), 7))
                     for tess in (0, 8) for mode, version in ((0, 1), (1, 0xFFFF), (2, 9))]}]
