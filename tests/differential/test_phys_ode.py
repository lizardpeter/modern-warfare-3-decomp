"""Physics wrappers using the Store ODE functions on both sides.

OBJECTS holds the bodies, user data and geometry so all writes to them are checked.
Some inputs place the body above 4 GiB in unused space in the fixture's dxWorld.
"""
import math
import random
import struct

from harness import OBJECTS, SCRATCH

CASES = []
GLOB = 0x1448E0B00
WORLD_DATA = GLOB + 0x68330
DATA = OBJECTS + 0x400
GEOM = OBJECTS + 0x600
BOX = GEOM + 0x200
WORLDS = range(5)
OUT = b"\xcc" * 12
IDENTITY = (1, 0, 0, 0, 1, 0, 0, 0, 1)


def case(name, inputs, ret="void"):
    CASES.append(dict(name="Phys_" + name, ret=ret, inputs=list(inputs), builds=["iw5mp_ship"]))


def floats(*values):
    return struct.pack(f"<{len(values)}f", *values)


def ode_matrix(axis):
    return b"".join(floats(*axis[i::3], 123.5) for i in range(3))


def axis_for(n):
    c, s = math.cos(n * 0.713), math.sin(n * 0.713)
    if n % 3 == 0:
        return c, s, 0, -s, c, 0, 0, 0, 1
    if n % 3 == 1:
        return c, 0, s, 0, 1, 0, -s, 0, c
    return 1, 0, 0, 0, c, s, 0, -s, c


def body_input(n, *args, world=None, geom=False):
    rng = random.Random(0x14024C500 + n)
    index = n % 5 if world is None else world
    address = GLOB + index * 0x14D70
    body = OBJECTS if n % 12 else address + 0x500
    raw = bytearray(0x170)
    struct.pack_into("<Q", raw, 0x10, DATA)
    struct.pack_into("<Q", raw, 0x20, address)
    struct.pack_into("<I", raw, 0x30, n * 73)
    if geom and n % 3:
        struct.pack_into("<Q", raw, 0x38, GEOM)

    def values(count=3):
        return [rng.uniform(-250, 250) for _ in range(count)]

    raw[0x84:0xB4] = ode_matrix(values(9))
    raw[0xB4:0xD8] = floats(1 / (n + 1), *values(8))
    raw[0xF0:0xF8] = struct.pack("<fI", 0.9, 37)
    raw[0x100:0x10C] = floats(*values())
    raw[0x120:0x150] = ode_matrix(axis_for(n))
    raw[0x150:0x170] = floats(*values(8))
    translation = (0, 0, 0) if n < 2 else values()
    saved = floats(*values(), *axis_for(n + 1))

    def setup(w):
        w.write(body, raw)
        w.write(DATA, floats(*translation))
        w.ptr(DATA + 0x10, body)
        w.write(DATA + 0x18, saved)
        if geom and n % 3:
            # A direct box or a transform with a nonzero offset and a child box.
            w.u32(GEOM + 8, int(n % 3 == 2))
            w.ptr(GEOM + 0x28, body + 0x100)
            w.ptr(GEOM + 0x30, body + 0x120)
            if n % 3 == 2:
                w.ptr(GEOM + 0x70, BOX)
                w.write(GEOM + 0x80, ode_matrix(IDENTITY))
                w.write(GEOM + 0xB0, floats(1.25, -9.5, 22))
                w.write(BOX + 0x70, floats(10, 20, 30))
            else:
                w.write(GEOM + 0x70, floats(3, 9, 1.5))
        if world is not None:
            fraction = (-0.125, 0, 0.5, 0.875, 1, 1.125)[n % 6]
            w.f32(WORLD_DATA + index * 0x130 + 8, fraction)

    return {"args": ([] if world is None else [world]) + [body, *args], "setup": setup}


rng = random.Random(0x24C210)
vectors = [floats(0, -0.0, 0), floats(1, 2, 3), floats(-250, 0.125, -6.5)]
vectors += [floats(*(rng.uniform(-1000, 1000) for _ in range(3))) for _ in range(57)]
for name in ("ObjGetVelocity", "ObjGetAngularVelocityRaw", "ObjGetCenterOfMass"):
    case(name, (body_input(n, OUT) for n in range(24)))
for name in ("ObjSetVelocity", "ObjSetAngularVelocity", "ObjSetAngularVelocityRaw", "ObjSetContactCentroid",
             "ObjAddRelativeTorque"):
    case(name, (body_input(n, v) for n, v in enumerate(vectors)))
case("ObjSetFriction", (body_input(n, ("f", v)) for n, v in enumerate([-1, 0, 0.125, 1.25, 1e20, float("nan")])))
case("ObjIsAsleep", (body_input(n) for n in range(32)), "bool")
case("ObjClearAutoDisable", (body_input(n) for n in range(32)))
case("ObjSetBreaksGlass", (body_input(n) for n in range(32)))
case("ObjGetRotation", (body_input(n, OUT * 3) for n in range(30)))
case("ObjGetPosition", (body_input(n, OUT, OUT * 3) for n in range(60)))
case("ObjGetCenterOfMassFromObjOrigin", (body_input(n, v, OUT) for n, v in enumerate(vectors)))
case("ObjGetPositionFromCenterOfMass",
     (body_input(n, floats(*axis_for(n + 3)), v, OUT) for n, v in enumerate(vectors)))
case("ObjGetInterpolatedState", (body_input(n, OUT, OUT + bytes(4), world=n % 5) for n in range(90)))
for name in ("ObjSetOrientation", "ObjUpdateTunnelTracePos"):
    case(name, (body_input(n, v, floats(*axis_for(n + 2)), geom=True) for n, v in enumerate(vectors)))
case("AdjustForNewCenterOfMass", (body_input(n, v, keep, geom=True) for n, v in enumerate(vectors) for keep in (0, 1)))
pairs = list(zip(vectors, vectors[::-1]))
case("ObjAddImpulse", (body_input(n, p, f, world=n % 5) for n, (p, f) in enumerate(pairs)))
case("ObjAddForce", (body_input(n, p, f) for n, (p, f) in enumerate(pairs)))
case("ObjGetEffectiveInverseMassAtPoint", (body_input(n, p, f) for n, (p, f) in enumerate(pairs)), "float")


def save_index(count, target):
    def setup(w):
        for i in range(count):
            w.ptr(OBJECTS + i * 0x200, OBJECTS + (i + 1) * 0x200 if i + 1 < count else 0)
        w.ptr(GLOB, OBJECTS if count else 0)
        w.ptr(OBJECTS + target * 0x200 + 0x20, GLOB)
    return {"args": [OBJECTS + target * 0x200], "setup": setup}


case("ObjGetSaveIndex", (save_index(count, target) for count in (0, 1, 2, 12, 32) for target in range(count + 1)), "uint")


def dvar(w, address, slot, value):
    w.ptr(address, SCRATCH + 0x100 * slot)
    w.f32(SCRATCH + 0x100 * slot + 0x10, value)


def auto_disable(linear, angular, time):
    def setup(w):
        dvar(w, 0x1448DF208, 0, linear)
        dvar(w, 0x1448DF210, 1, angular)
        dvar(w, 0x1448DF218, 2, time)
    return {"args": [OBJECTS], "setup": setup}


case("ObjSetAutoDisableFaster", (auto_disable(x, a, t) for x in [0, 12.345, 40] for a in [0, 90, 270, 520.5]
                                 for t in [0, 0.5, 0.9]))
case("GetWorldData", ([index] for index in WORLDS), "uint64")
case("SetWorldClipMask", ([index, mask] for index in WORLDS for mask in [0, 1, 0xABCDEF, 0xffffffff]))
for name in ("SetCollisionCallback", "SetImpactCallback"):
    case(name, ([index, fn] for index in WORLDS for fn in (0, 0x140001230, 0x7fffabcd1234)))


def world_input(index, n, *args):
    def setup(w):
        data = WORLD_DATA + 0x130 * index
        w.u32(data + 0xF4, 0x81110101 * (n + 1))
        w.write(data + 0xE8, floats(n * 0.25, -0.25, 0.875))
        dvar(w, 0x1448DF1D8, 0, -800 + n)
        dvar(w, 0x1448DF1E0, 1, -1000 + n)
        w.write(data + 0x104, floats(0.01, 0.02, -1, -2, 11.125, 12.125, 0.3456, 0.6789))
        w.u32(OBJECTS + 0x30, 0x40)
        w.u32(OBJECTS + 0x230, 0xFFFFFFBF)
    return {"args": [index, *args], "setup": setup}


case("GetWorldClipMask", (world_input(i, n) for i in WORLDS for n in range(4)), "int")
case("GetGravityAccel", (world_input(i, n, OUT) for i in WORLDS for n in range(8)))
for name in ("GetContactCFM", "GetContactERP"):
    case(name, (world_input(i, 0, ("f", step), a, b) for i in WORLDS for step in (0, 0.017, 0.05, 0.0625, -1)
                for a in (0, OBJECTS, OBJECTS + 0x200) for b in (0, OBJECTS, OBJECTS + 0x200)), "float")


def jitter(index, count, outer):
    def setup(w):
        w.u32(WORLD_DATA + index * 0x130 + 0x30, count)
        w.ptr(GLOB + index * 0x14D70, OBJECTS)
        for n, delta in enumerate((0, 0.25, outer, outer + 0.125, 10)):
            body = OBJECTS + 0x200 * n
            w.ptr(body, body + 0x200 if n < 4 else 0)
            w.u32(body + 0x30, 0x14)
            w.write(body + 0xF0, struct.pack("<fI", 1.25, 17))
            # The original distance test ignores Z and includes the exact boundary.
            w.write(body + 0x100, floats(10, 20 + delta, n * 1234))
    return {"args": [index, floats(10, 20, 30), ("f", 0.25), ("f", outer), ("f", -1), ("f", 2.125)], "setup": setup}


case("AddJitterRegion", (jitter(i, n, r) for i in WORLDS for n in range(6) for r in (0, 1, 8.25)))
