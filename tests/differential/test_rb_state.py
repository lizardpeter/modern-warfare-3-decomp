"""gfx_d3d/rb_state.cpp: RB_InitSceneViewport (Store 1401B9900), from vidConfig's display size."""
import struct


def world(width, height):
    def run(w):
        w.write(0x144432668, struct.pack("<ii", width, height))
        w.write(0x144191C70 + 0x17F8, struct.pack("<4i", 1, 2, 3, 4))
    return run


CASES = [{"name": "RB_InitSceneViewport", "ret": "void", "builds": ["iw5mp_ship"],
          "inputs": [{"args": [], "setup": world(*size)} for size in ((1920, 1080), (640, 480), (0, 0))]}]
