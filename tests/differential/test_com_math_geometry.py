"""Store vector, geometry, camera and tracking math. Check return values and all output buffers."""
import itertools
import math
import random
import struct

from unicorn import x86_const as X

from harness import SCRATCH, _set_xmm_double, _xmm_double

rng = random.Random(0x825D80F8)
NAN = struct.unpack("<f", struct.pack("<I", 0x7FC12345))[0]
SPECIAL = (0.0, -0.0, 1.0, -1.0, 1e-45, -1e-45, 1e-24, 1e20, -1e20, math.inf, -math.inf, NAN)


def pack(*values):
    return struct.pack(f"<{len(values)}f", *values)


def out(n):
    return b"\xcc" * (n * 4)


def floats(*args):
    return [("f", x) for x in args]


def vector(n=3, span=1024):
    return pack(*(rng.uniform(-span, span) for _ in range(n)))


CASES = []


def case(name, inputs, ret="void", **hooks):
    CASES.append({"name": name, "ret": ret, "builds": ["iw5mp_ship"], "inputs": list(inputs), **hooks})


# Short/long angular paths, exact half turns, signed zero, equal and overshooting steps.
# Keep both angle inputs bounded: the original wraps with repeated +/- 360.
track = [floats(target, current, rate, dt)
         for target, current in [(0.0, -0.0), (-0.0, 0.0), (0.001, 0), (0.00100001, 0), (-0.00100001, 0),
                                 (1, 0), (-1, 0), (179, -179), (-179, 179), (180, 0), (-180, 0),
                                 (900, 0), (-900, 0), (720, 345), (1, 361)]
         for rate, dt in [(0, 0), (1, 1), (-2, 0.5), (0.1, 0.1), (360, 1), (60, 0.016), (NAN, 1), (1, math.inf)]]
track += [floats(rng.uniform(-1500, 1500), rng.uniform(-1500, 1500), rng.uniform(-10, 100), rng.random())
          for _ in range(128)]
for name in ("LinearTrack", "DiffTrack", "LinearTrackAngle", "DiffTrackAngle"):
    case(name, track, "float")

graphs = [[count, pack(0, 0), ("f", 0.5)] for count in (-1, 0, 1)]
for knots in [[0, 0, 1, 1], [0, 1, 0.5, 0, 1, 1], [0, 0, 0, 1, 1, 0], [0, 0, NAN, 0, 1, 1],
              [0, 0.2, 0.1, 0.9, 0.25, 0.5, 0.5, 1, 0.9, 0, 1, 0.1]]:
    graphs += [[len(knots) // 2, pack(*knots), ("f", x)] for x in
               (*SPECIAL, 0.1, 0.25, 0.49999997, 0.5, 0.50000006, 0.9, 1.000001, *[rng.random() for _ in range(20)])]
case("GraphGetValueFromFraction", graphs, "float")

compare = [[pack(0, 0, 0), pack(0, 0, x), ("f", eps), n]
           for x in (*SPECIAL, 1.0000001) for eps in (0, 1, -1, NAN) for n in (2, 3)]
compare += [[bytes(4), bytes(4), ("f", 0), n] for n in (-1, 0)]
compare += [[vector(n, 1), vector(n, 1), ("f", rng.uniform(0, 2)), n] for n in range(1, 18) for _ in range(5)]
case("VecNCompareCustomEpsilon", compare, "int")

vectors = [pack(x, y) for x in SPECIAL for y in (0, -0.0, 1, -1, x)] + [vector(2) for _ in range(100)]
pairs = [[v, w] for v, w in zip(vectors, reversed(vectors))] + [[v, v] for v in vectors[:60]]
case("Vec2Distance", pairs, "float")
case("Vec2DistanceSq", pairs, "float")
case("Vec2NormalizeTo", [[v, out(2)] for v in vectors])
directions = [pack(*xyz) for xyz in itertools.product((-1, -0.0, 1), repeat=3)]
directions += [pack(*xyz) for x in SPECIAL for xyz in ((x, 0, 0), (0, x, 0), (0, 0, x), (x, -x, x))]
case("Vec3ProjectionCoords", [[v, out(1), out(1)] for v in directions + [vector() for _ in range(128)]])

zero = pack(0, 0, 0)
x_axis = pack(1, 0, 0)
points = [[pack(x, y, 0), zero, x_axis] for x in (-1, -0.0, 0, 0.5, 1, 1.000001, 2) for y in (0, 1, -5)]
points += [[v, zero, zero] for v in (zero, x_axis, pack(-0.0, 1, 2))]  # degenerate segments
points += [[vector(), vector(), vector()] for _ in range(160)]
case("ProjectPointOntoVectorDir", [args + [out(3), out(1)] for args in points])
case("PointToLineSegmentDistSq", points, "float")
case("ProjectPointOnPlane", [[p, d, out(3)] for p, _, d in points])
lines = [[zero, x_axis, pack(1, 2, 3), pack(dx, dy, 0), out(1), out(1)]
         for dx in (-1, 0, 1) for dy in (0, 1e-5, 0.0999, 0.1, 0.1001, 1)]
lines += [[vector(), vector(), vector(), vector(), out(1), out(1)] for _ in range(128)]
case("ClosestApproachOfTwoLines", lines)

identity = pack(1, 0, 0, 0, 1, 0, 0, 0, 1)
axes = [identity, bytes(36), pack(-0.0, 1, 0, -1, 0, -0.0, 0, 0, 1), pack(1, 2, 3) * 3]
axes += [vector(9, 1) for _ in range(72)]
axes += [pack(*(math.ldexp(rng.uniform(-1, 1), rng.randint(-30, 30)) for _ in range(9))) for _ in range(32)]
placements = [axis + (zero if i < 4 else vector()) for i, axis in enumerate(axes)]
case("Vec3Rotate", [[vector(), axis, out(3)] for axis in axes])
case("Vec3RotateTranspose", [[vector(), axis, out(3)] for axis in axes])
case("MatrixIdentity44", [[out(16)], [bytes(64)]])
case("MatrixMultiply", [[a, b, out(9)] for a, b in zip(axes, reversed(axes))])
case("MatrixMultiply43", [[a, b, out(12)] for a, b in zip(placements, reversed(placements))])
case("MatrixTranspose", [[rng.randbytes(36), out(9)] for _ in range(32)])
case("MatrixInverse", [[axis, out(9)] for axis in axes])
case("MatrixInverseOrthogonal43", [[m, out(12)] for m in placements])
case("MatrixTransformVector43", [[vector(), m, out(3)] for m in placements])
case("MatrixTransposeTransformVector43", [[vector(), m, out(3)] for m in placements])
case("MatrixForViewer", [[m[36:], m[:36], out(16)] for m in placements])
case("MatrixForViewerNoOrigin", [[axis, out(16)] for axis in axes])

fovs = [(1, 1), (0.5, 1), (0, -0.0), (-1, 1), (1e-4, 1e4)] + [(rng.random(), rng.random()) for _ in range(16)]
case("FinitePerspectiveMatrix", [floats(x, y, near, far) + [out(16)] for x, y in fovs
                                for near, far in [(0.1, 1024), (1, 1), (1, 1.000001), (128, 32), (0, 0), (0, 1e30)]])
case("InfinitePerspectiveMatrix", [floats(x, y, near) + [out(16)] for x, y in fovs for near in (0, -0.0, 0.1, 1, 5, 1024)])

rects = [[pack(-1, -1), pack(1, 1), pack(x, y), pack(x + 1, y + 1)] for x in (*SPECIAL, 1.000001) for y in (-2, -1, 0, 1)]
rects += [[vector(2) for _ in range(4)] for _ in range(120)]
case("BoundsOverlap2D", rects, "int")
case("ExpandBounds2D", rects)

windings = []
for i, j in itertools.permutations(range(3), 2):
    def point(x, y):
        v = [23, 23, 23]
        v[i], v[j] = x, y
        return pack(*v)

    square = [point(0, 0), point(0, 1), point(1, 1), point(1, 0)]
    for polygon in (square, square[::-1], square[:3], square[:1], []):
        for x, y in [(0, 0), (0.25, 0.5), (1, 1), (1, 0.5), (0.5, -1e-7), (1.000001, 0.5), (-1, 0.5)]:
            windings.append([b"".join(polygon) or zero, len(polygon), i, j, point(x, y)])
case("ProjectedWindingContainsCoplanarPoint", windings, "int")

boxes = [[pack(x, 0, 0), ("f", radius), zero + pack(1, 2, 3)] for x in (*SPECIAL, 2, 2.000001) for radius in (0, 1, -1)]
boxes += [[vector(), ("f", rng.uniform(0, 2000)), vector() + pack(*(rng.uniform(0, 100) for _ in range(3)))] for _ in range(128)]
case("CullBoxFromSphere", boxes, "bool")
cones = [[zero, x_axis, ("f", c), ("f", 1), pack(x, y, 0)]
         for c in (0, 0.5, math.sqrt(0.5), 1) for x in (-2, -1, 0, 1, 1.000001) for y in (0, 0.5, 1)]
cones += [[vector(), x_axis, ("f", rng.random()), ("f", rng.uniform(0, 1024)), vector()] for _ in range(128)]
case("PointInsideCone", cones, "bool")

# Exercise truncation just below, at and above negative multiples of 65536 after the update.
seeds = [0, 1, 0x7fffffff, 0x80000000, 0xffffffff]
seeds += [0x8dbdbb1e, 0x7c77a683, 0x6b3191e8, 0x2258bb1e, 0x1112a683, 0xffcc91e8, 0x0dbdbb1e]
seeds += [rng.getrandbits(32) for _ in range(160)]
case("RandWithSeed", [[struct.pack("<I", seed)] for seed in seeds], "int")

HOLD_RAND = 0x14056ACD8
RAND = "api-ms-win-crt-utility-l1-1-0.dll!rand"


def seeded(args, seed):
    return {"args": args, "setup": lambda w: w.u32(HOLD_RAND, seed)}


def with_rand(args, value):
    return {"args": args, "setup": lambda w: w.u32(SCRATCH, value)}


def rand(mu):
    return struct.unpack("<I", mu.mem_read(SCRATCH, 4))[0]


rand_samples = [0, 1, 2, 16383, 16384, 16385, 32766, 32767] + [rng.randrange(32768) for _ in range(48)]
for name in ("random", "crandom"):
    case(name, [with_rand([], r) for r in rand_samples], "float", fakes={RAND: rand}, observe={RAND: ""})

case("GetRandSeed", [[]], "uint64")
case("flrand", [seeded(floats(a, b), s) for a, b in ((0, 1), (1, 1), (-100, 500), (10, -10), (-0.0, 0))
                for s in seeds[:36]], "float")
case("irand", [seeded([a, b], s) for a, b in ((0, 1), (1, 1), (-100, 500), (10, -10), (-2**31, 2**31 - 1),
                                              (2**31 - 1, -2**31)) for s in seeds[:36]], "int")

case("ByteToDir", [[b, out(3)] for b in [-2**31, -1, *range(256), 2**31 - 1]])
case("DirToByte", [[0]] + [[v] for v in directions + [vector() for _ in range(84)]], "uchar")
case("Vec3Normalize", [[v] for v in directions + [vector() for _ in range(96)]], "float")
basis = directions[:27] + [zero, x_axis, pack(0, 1, 0), pack(0, 0, 1), pack(0.6, 0.8, 0)]
basis += [vector(3, 1) for _ in range(96)]
case("PerpendicularVector", [[v, out(3)] for v in basis])
case("Vec3Basis_RightHanded", [[v, out(3), out(3)] for v in basis])

# Use the same platform math on both sides of the UCRT boundary. The original calls
# double sin/cos on float arguments in most routines, but sinf/acosf for slerp.
def unary(fn, single=False):
    def run(machine, mu):
        if single:
            bits = mu.reg_read(X.UC_X86_REG_XMM0) & 0xffffffff
            x = struct.unpack("<f", struct.pack("<I", bits))[0]
        else:
            x = _xmm_double(mu, X.UC_X86_REG_XMM0)
        try:
            value = fn(x)
        except ValueError:
            value = math.nan
        if single:
            mu.reg_write(X.UC_X86_REG_XMM0, struct.unpack("<I", pack(value))[0])
        else:
            _set_xmm_double(mu, value)
    return run, 0


MATH = "api-ms-win-crt-math-l1-1-0.dll!"
TRIG = {MATH + "sin": unary(math.sin), MATH + "cos": unary(math.cos)}
angles = [0.0, -0.0, 1e-30, -0.001, 45, 89.99999, 90, 90.00001, -90, 135, 179.99998, 180, -180, 270,
          359.99997, 360, -720, 1e7] + [rng.uniform(-1440, 1440) for _ in range(54)]
euler = [pack(a, 0, 0) for a in angles[:18]] + [pack(0, a, -a) for a in angles[:18]] + [vector(3, 360) for _ in range(64)]
case("Q_acos", [floats(x) for x in (*SPECIAL, -1.0001, -0.99999994, 0.99999994, 1.0001)] +
     [floats(rng.uniform(-1, 1)) for _ in range(64)], "float", imports={MATH + "acos": unary(math.acos)})
case("VectorAngleMultiply", [[vector(), ("f", a)] for a in angles], imports=TRIG)
case("MatrixRotationZ", [[out(9), ("f", a)] for a in angles], imports=TRIG)
case("AngleAxisToQuat", [[("f", a), axis, out(4)] for a in angles for axis in (x_axis, vector(3, 1))], imports=TRIG)
case("RotationMatrix", [[axis, ("f", a), out(9)] for a in angles for axis in (x_axis, vector(3, 1))], imports=TRIG)
case("RotatePointAroundVector", [[out(3), axis, vector(), ("f", a)] for a in angles for axis in (x_axis, vector(3, 1))],
     imports=TRIG)
case("RotationToYaw", [[v] for v in vectors], "float")
case("TanHalfAngles", [floats(a, ratio) + [out(1), out(1)] for a in angles for ratio in (1, 4/3, 16/9)])
case("PitchForYawOnNormal", [[("f", a), normal] for a in angles for normal in (x_axis, pack(0, 0, 1), vector(3, 1))],
     "float", imports={**TRIG, MATH + "atanf": unary(math.atan, True)})
case("NearestPitchAndYawOnPlane", [[v, normal, out(3)] for v in euler for normal in (x_axis, vector(3, 1))], imports=TRIG)
case("AxisRandomAroundForward", [with_rand([v, out(3), out(3)], r) for v, r in zip(basis, rand_samples * 3)],
     imports=TRIG, fakes={RAND: rand}, observe={RAND: ""})
case("YawToAxis", [[("f", a), out(9)] for a in angles], imports=TRIG)
for name, n in [("YawVectors", 3), ("YawVectors2D", 2)]:
    case(name, [[("f", a), out(n) if mask & 1 else 0, out(n) if mask & 2 else 0]
                for a in angles for mask in range(4)], imports=TRIG)
case("AngleVectors", [[v, out(3) if mask & 1 else 0, out(3) if mask & 2 else 0, out(3) if mask & 4 else 0]
                      for v in euler[:18] for mask in range(8)] + [[v, out(3), out(3), out(3)] for v in euler[18:]],
     imports=TRIG)
for name, n in [("AnglesToAxis", 9), ("RadianToAxis", 9), ("AnglesToQuat", 4)]:
    case(name, [[v, out(n)] for v in euler], imports=TRIG)
# 180-degree turns force all three fallback candidates in AxisToQuat.
turns = [pack(x, 0, 0, 0, y, 0, 0, 0, z) for x, y, z in ((1, -1, -1), (-1, 1, -1), (-1, -1, 1))]
case("AxisToQuat", [[axis, out(4)] for axis in axes + turns])
case("AxisToAngles", [[axis, out(3)] for axis in axes + turns], imports=TRIG)

quats = [pack(0, 0, 0, 1), pack(0, 0, 0, -1), pack(1, 0, 0, 0), pack(0, 1, 0, 0), pack(0, 0, 1, 0),
         pack(-0.0, 0, -0.0, 0), pack(1e-30, 0, 1e-30, 0), pack(0.5, 0.5, 0.5, 0.5)]
for _ in range(88):
    q = [rng.uniform(-1, 1) for _ in range(4)]
    quats.append(pack(*(x / math.hypot(*q) for x in q)))
quats += [vector(4, 16) for _ in range(48)]
case("Vec4Normalize", [[v] for v in quats + [pack(x, 1, 0, -2) for x in SPECIAL]], "float")
case("QuatInverse", [[q, out(4)] for q in quats + [rng.randbytes(16) for _ in range(16)]])
case("QuatToAxis", [[q, out(9)] for q in quats])
case("UnitQuatToAxis", [[q, out(9)] for q in quats])
case("UnitQuatToForward", [[q, out(3)] for q in quats])
case("UnitQuatToAngles", [[q, out(3)] for q in quats], imports=TRIG)
# Both hemispheres and both sides of the single-precision slerp cutoff, with extrapolation.
blends = [[quats[0], pack(math.sqrt(1 - w * w), 0, 0, w), ("f", t), out(4)]
          for w in (-1, -0.950001, -0.95, -0.949999, 0, 0.949999, 0.95, 0.950001, 1)
          for t in (-0.5, 0, 0.2, 0.5, 1, 1.5)]
blends += [[a, b, ("f", rng.uniform(-0.2, 1.2)), out(4)] for a, b in zip(quats, reversed(quats))]
case("QuatLerp", blends)
case("QuatNlerp", blends)
case("QuatSlerp", blends, imports={MATH + "sinf": unary(math.sin, True), MATH + "acosf": unary(math.acos, True)})
case("ColorNormalize", [[v, out(3)] for v in directions + [vector() for _ in range(64)]], "float")
case("CullSphereFromCone", [[origin, axis, c, point, r] for origin, axis, c, r, point in cones], "bool")

# Exercise plane rejection, a box straddling the apex, and tangent distances on either side of a face.
box_cones = [[zero, x_axis, ("f", c), pack(x, y, 0, 1, 1, 1)]
             for c in (0, 0.5, math.sqrt(0.5), 0.99999, 1)
             for x in (-2, -1, 0, 1) for y in (0, 1, 3, 4, 4.000001)]
for _ in range(128):
    direction = [rng.uniform(-1, 1) for _ in range(3)]
    unit = pack(*(x / math.hypot(*direction) for x in direction))
    box_cones.append([vector(), unit, ("f", rng.random()), vector() + pack(*(rng.uniform(0, 128) for _ in range(3)))])
case("CullBoxFromCone", box_cones, "bool")
case("CullBoxFromConicSectionOfSphere", [[o, d, c, ("f", radius), box] for o, d, c, box in box_cones
                                        for radius in (1, 4096)], "bool")
