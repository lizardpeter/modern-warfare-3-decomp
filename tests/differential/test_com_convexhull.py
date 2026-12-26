"""Compare hull outputs, in-place translation, and the order arrays after each stage."""
import math
import random
import struct

rng = random.Random(0x825D5708)


def vertices(points):
    return b"".join(struct.pack("<2f", *p) for p in points)


def indices(order, capacity=64):
    return struct.pack(f"<{len(order)}I", *order) + b"\xcc" * (4 * (capacity - len(order)))


def ring(n, scale=1.0):
    return [(scale * math.cos(math.tau * i / n), scale * math.sin(math.tau * i / n)) for i in range(n)]


def cloud(n):
    return [(rng.uniform(-100, 100), rng.uniform(-100, 100)) for _ in range(n)]


shapes = [
    [(0, 0), (1, 0), (0, 1)],
    [(0, 1), (0, 0), (1, 0)],
    [(-1, 0), (0, 0), (1, 0)],
    [(0, 0)] * 64,
    [(100 + i, 100 + 2 * i) for i in range(32)],
    [(2, 7), (2, 7), (2, 7), (2, 7), (2, 6)],
    [(0, 0), (1, 0), (1, 1), (0, 1)] * 4,
    [(1e7, 1e7), (1e7 + 8, 1e7), (1e7 + 4, 1e7 + 8), (1e7 + 4, 1e7 + 1)],
]
for scale in (0.00099, 0.001, 0.00101, 1, 1000):
    shapes += [ring(n, scale) for n in (3, 4, 5, 8, 17, 31, 64)]
for n in range(3, 65):
    shapes.append(cloud(n))
    shapes.append([(rng.randrange(-2, 3), rng.randrange(-2, 3)) for _ in range(n)])

grow, recurse = [], []
for candidates in [[], [(1, 0)], [(-1, 0)], [(0, 0)] * 5, [(3, 0), (3, 0), (-3, 0), (-3, 0)],
                   [(x, 0) for x in (0, 0.00099, -0.00099, 0.001, -0.001, 0.00101, -0.00101)],
                   *[cloud(n) for n in range(1, 62)], *[ring(n) for n in range(3, 26)]]:
    n = len(candidates)
    order = list(range(2, n + 2))
    rng.shuffle(order)
    points = vertices([(0, -128), (0, 128), *candidates])
    args = [points, indices(order), n]
    grow.append(args + [indices([0, 1])])
    # Both an interior edge and the closing edge. The untouched tail of each array is also compared.
    recurse.append(args + [0, 1, indices([0, 1]), 2])
    recurse.append(args + [1, 0, indices([0, 1]), 2])

CASES = [
    {"name": "Com_ConvexHull", "ret": "uint",
     "inputs": [[vertices(shape), len(shape), b"\xcc" * 512] for shape in shapes]},
    {"name": "Com_InitialHull", "ret": "void",
     "inputs": [[vertices(shape), indices([]), len(shape), indices([])] for shape in shapes]},
    {"name": "Com_GrowInitialHull", "ret": "uint", "inputs": grow},
    {"name": "Com_RecursivelyGrowHull", "ret": "uint", "inputs": recurse},
    {"name": "Com_TranslatePoints", "ret": "void",
     "inputs": [[vertices(shape), len(shape), vertices([shift])] for shape in shapes[:40]
                for shift in [(0.0, -0.0), (1, 2), (-1e6, 1e6)]] + [[bytes(8), 0, bytes(8)]]},
]
