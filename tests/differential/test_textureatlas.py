"""Texture tile origins and scales, including odd dimensions and rows outside the atlas."""
import random

rng = random.Random(0x82613318)


def args(index, width, height):
    return [index, width, height] + [b"\xcc" * 4] * 4


regular = []
for width, height in [(1, 1), (2, 4), (3, 5), (7, 11), (17, 3), (64, 128), (1, 0), (0x80000001, 0xffffffff)]:
    for index in (0, 1, width - 1, width, width + 1, width * height - 1, width * height, 0xffffffff):
        regular.append(args(index & 0xffffffff, width, height))
regular += [args(rng.getrandbits(32), rng.randint(1, 0xffffffff), rng.randint(1, 0xffffffff)) for _ in range(120)]
bits = [args(index, w, h) for w in (0, 1, 3, 8, 16, 31, 32, 35, 0xffffffff)
        for h in (0, 1, 5, 31, 33) for index in (0, 1, 7, 8, 0xffffffff)]

CASES = [
    {"name": "TextureAtlas_GetCoords_ByIndex", "ret": "void", "inputs": regular},
    {"name": "TextureAtlas_GetCoords_ByIndex_Pow2Bits", "ret": "void", "inputs": bits},
]
