"""Animated 2D materials. Exercise disabled paths, frame boundaries and the truncated period."""
import struct

from harness import SCRATCH


def sample(rows, columns, fps, time):
    def setup(w):
        # Empty, null and single-tile materials must not even read the dvar.
        w.ptr(0x14442F098, SCRATCH if rows and columns and rows * columns > 1 else 0)
        w.u32(SCRATCH + 0x10, fps)
        w.u32(0x14443261C, time)

    material = 0 if rows is None else struct.pack("<10xBB116x", rows, columns)
    coords = [struct.pack("<f", value) for value in (0.625, -0.25, -1.75, 3.8125)]
    return {"args": [material, *coords], "setup": setup}


inputs = [sample(rows, cols, 15, 37) for rows, cols in [(None, None), (0, 0), (1, 0), (0, 7), (1, 1)]]
for rows, cols in [(2, 1), (1, 3), (2, 4), (7, 11), (255, 251)]:
    for fps in (-3, 0, 1, 15, 24, 59, 120):
        frame = 1000 // max(1, fps)
        period = rows * cols * 1000 // max(1, fps)
        for time in [0, frame - 1, frame, frame + 1, period - 1, period, period + 1, 2 * period - 1, 0xffffffff]:
            inputs.append(sample(rows, cols, fps, time))

CASES = [
    {"name": "Material_Process2DTextureCoordsForAtlasing", "ret": "void", "inputs": inputs, "builds": ["iw5mp_ship"]},
    {"name": "Material_GetDefault2DTextureCoordsForAtlasing", "ret": "void", "inputs": inputs, "builds": ["iw5mp_ship"]},
    {"name": "Material_SetTextureAtlasTime", "ret": "void", "inputs": [[x] for x in (0, 1, 1000, 0x80000000, 0xffffffff)]},
]
