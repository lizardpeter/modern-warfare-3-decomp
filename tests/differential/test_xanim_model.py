"""Synthetic model hierarchies and physics bounds. Check cached indices, actual pointed-to
bone addresses, untouched mask words, and every written pose component."""
import random
import struct

from harness import OBJECTS, SCRATCH
from test_com_math_geometry import TRIG

CASES = []
MODELS = SCRATCH
FIRST = SCRATCH + 0x1000
COLL = SCRATCH + 0x20000
GEO = COLL + 0x100
BRUSH = COLL + 0x200
POSE = OBJECTS + 0x500
OUT = b"\xcc" * 12
FULL = b"\xff" * 24
EMPTY = bytes(24)
STRIPES = b"\xa5\x5a\x5a\xa5" * 6
rng = random.Random(0x82617380)


def case(name, inputs, ret="void"):
    # Local tag rotation uses the same double sin/cos UCRT calls as the angle helpers.
    trig = name in {"DObjSetControlTagAngles", "DObjSetLocalTag", "DObjSetLocalTagInternal", "DObjSetLocalBoneIndex"}
    CASES.append(dict(name=name, ret=ret, inputs=list(inputs), builds=["iw5mp_ship"], imports=TRIG if trig else {}))


def floats(*values):
    return struct.pack(f"<{len(values)}f", *values)


def model(n, count, roots, collmap=0, loaded=0, lods=4):
    address = FIRST + n * 0x5000
    buf = bytearray(0x1A0)
    struct.pack_into("<QBBB", buf, 0, address + 0x200, count, roots, 10)
    struct.pack_into("<QQ", buf, 0x28, address + 0x300, address + 0x500)
    struct.pack_into("<QQ", buf, 0x50, address + 0x800, address + 0x220)
    for i, dist in enumerate((8.0, 16.5, 20.0, 100.0)):
        struct.pack_into("<fHH", buf, 0x60 + i * 0x38, dist, i + 1, i * (i + 1) // 2)
        struct.pack_into("<Q", buf, 0x88 + i * 0x38, address + 0x4000 + i * 0x100)
    struct.pack_into("<bb", buf, 0x140, loaded, lods)
    struct.pack_into("<IQf6f", buf, 0x154, [0x100, 0x40000, 0x80000000][n], address + 0x2800,
                     8.5 + n, 1, 2.25, -3.875, 6.125, -7, 0)
    struct.pack_into("<QQ", buf, 0x188, 0x140001230 + n, collmap)
    return buf


def obj(counts, hidden=EMPTY, anim=STRIPES, skel=STRIPES, pose=POSE, timestamp=27):
    buf = bytearray(b"\xcc" * 0xB0)
    struct.pack_into("<BB", buf, 0xD, len(counts), sum(counts))
    struct.pack_into("<I", buf, 0x14, 1)
    buf[0x18:0x30] = anim
    buf[0x60:0x78] = skel
    struct.pack_into("<i4xQf", buf, 0x78, timestamp, pose, 44.625)
    buf[0x8C:0xA4] = hidden
    struct.pack_into("<Q", buf, 0xA8, MODELS)
    return bytes(buf)


def hierarchy(counts=(5, 4, 3), coll=False, brush=False, degenerate=False):
    blocks = []
    for n, count in enumerate(counts):
        address = FIRST + n * 0x5000
        roots = min(count, 2)
        names = [(11, 35, 77, 8, 12), (11, 6, 9, 8), (44, 35, 9)][n]
        bones = [names[i] if i < len(names) else 100 + i for i in range(count)]
        # Two independent trees, then grandchildren in the first.
        parents = bytes(2 if i <= 3 else 1 for i in range(roots, count))
        base, info = bytearray(), bytearray()
        for i in range(count):
            base.extend(struct.pack("<16x3f4x", i * 1.125, -i, i * 0.125 + 7.75))
            size = [0.375 + i, 1.25, 2.5]
            if degenerate or i % 7 == 3:
                size[i % 3] = 0
            info.extend(struct.pack("<7f", i * 0.333, 11.625 - i * 0.05, -20.375, *size, 99))
        blocks.extend([(MODELS + n * 8, struct.pack("<Q", address)),
                       (address, model(n, count, roots, COLL if coll else 0)),
                       (address + 0x200, [b"base\0", b"frame\0", b"BASE\0"][n]),
                       (address + 0x300, struct.pack(f"<{count}H", *bones)), (address + 0x500, parents),
                       (address + 0x800, base), (address + 0x2800, info)])

    def setup(w):
        for va, buf in blocks:
            if buf:
                w.write(va, buf)
        if coll:
            w.ptr(COLL + 0x10, GEO)
            w.write(COLL + 0x18, floats(-42.5, 17.125, 60))
            w.ptr(GEO, BRUSH if brush else 0)
            w.write(GEO + 0x30, floats(2, 3, 5, 7, 11, 13))
            w.write(BRUSH, floats(17, 19, 23, 29, 31, 37))

    return setup


def sample(setup, *args):
    return {"setup": setup, "args": list(args)}


setup = hierarchy()
MODELS_3 = (5, 4, 3)
OBJ = obj(MODELS_3)
many = [(), (0,), (1,), (5,), (5, 4), MODELS_3, (65, 12, 3), (192,)]
not_empty = many[1:]
for name, ret in [("DObjGetFirstModel", "uint64"), ("DObjGetPhysPreset", "uint64"), ("DObjGetName", "uint64"),
                  ("DObjGetRootBoneCount", "uint")]:
    case(name, (sample(hierarchy(counts), obj(counts)) for counts in not_empty), ret)
case("DObjGetModel", (sample(hierarchy(counts), obj(counts), i) for counts in many for i in range(len(counts))), "uint64")
case("DObjGetModelRootBoneIndex", (sample(hierarchy(counts), obj(counts), i)
                                   for counts in many for i in range(-1, len(counts) + 1)), "uchar")
case("DObjGetBoneInfo", (sample(hierarchy(counts), obj(counts), b"\xcc" * (8 * (sum(counts) + 1))) for counts in many))
case("DObjGetBounds", ([obj(counts), OUT * 2] for counts in many))
case("DObjPhysicsGetBounds", (sample(hierarchy(counts), obj(counts), OUT * 2) for counts in not_empty))
case("DObjGetVisibleBounds", (sample(hierarchy(counts, degenerate=deg), obj(counts, hidden=hidden), OUT * 2)
                               for counts in not_empty for deg in (False, True) for hidden in (EMPTY, FULL, STRIPES)))
for name in ("DObjGetContents", "DObjGetContentsLocal"):
    case(name, (sample(hierarchy(counts), obj(counts)) for counts in many), "int")
case("DObjHasContents", (sample(hierarchy(counts), obj(counts), mask)
                         for counts in many for mask in (0, 1, 0x100, 0x40000, 0x80000000, -1)), "int")

# Cached 0xff misses, 0xfe starts, stale indices and duplicate names across several models.
names = (0, 6, 8, 9, 11, 35, 44, 77, 65547)
indices = (0, 1, 4, 5, 8, 10, 11, 12, 0xFE, 0xFF)
case("DObjGetBoneIndex", (sample(setup, OBJ, name, bytes([index])) for name in names for index in indices), "int")
case("DObjGetBoneIndexFromStartModel", (sample(setup, OBJ, name, start, bytes([index]))
                                        for start in (-1, 0, 1, 2, 3) for name in names for index in indices), "int")
case("DObjGetNextChildBoneIndex", (sample(setup, OBJ, parent, bytes([index])) for parent in range(13)
                                   for index in indices), "int")
case("DObjGetNextBoneIndex", (sample(setup, OBJ, name, index) for name in names for index in indices), "uchar")
case("DObjGetReverseBoneIndex", (sample(setup, OBJ, name) for name in names), "uchar")
model_names = [b"base\0", b"FraMe\0", b"missing\0"]
case("DObjGetNextModelBoneIndex", (sample(setup, OBJ, m, name, index)
                                   for name in names for m in model_names for index in indices), "uchar")
case("DObjGetReverseModelBoneIndex", (sample(setup, OBJ, m, name) for name in names for m in model_names), "uchar")
case("XModelGetBoneIndex", (sample(setup, FIRST, name, start, b"\xcc")
                            for name in names for start in (0, 2, 30, 253, 0xffffffff)), "int")
case("XModelGetNextChildBoneIndex", (sample(setup, FIRST, parent, offset, bytes([index]))
                                     for parent in range(6) for offset in (0, 5, 40) for index in indices), "int")

for name, ret in [("XModelGetRadius", "float"), ("XModelGetContents", "int"), ("XModelNumBones", "int")]:
    case(name, ([model(n, count, 1)] for n in range(3) for count in (0, 1, 31, 192, 255)), ret)
case("XModelGetBounds", ([model(n, 3, 1), OUT * 2] for n in range(3)))
case("XModelGetNumLods", ([model(0, 1, 1, lods=n)] for n in (-1, 0, 1, 4, 127)), "int")
case("XModelGetSurfaces", (sample(setup, FIRST, b"\xcc" * 8, lod) for lod in range(4)), "int")
for name, ret in [("XModelGetLodInfo", "uint64"), ("XModelGetSkins", "uint64"), ("XModelGetSurfCount", "uint")]:
    case(name, (sample(setup, FIRST + n * 0x5000, lod) for n in range(3) for lod in range(4)), ret)
case("XModelGetLodForDist", ([model(0, 3, 2, loaded=f, lods=n), ("f", d), ("f", out)]
                             for n in range(5) for f in range(n + 1)
                             for d in (-1, 8, 16.499, 16.5, 20, 101, float("nan"))
                             for out in (0, 16.5, 99.999, 100, float("nan"))), "int")

for name, ret in [("DObjGetNumModels", "int"), ("DObjNumBones", "int"), ("DObjGetAllocSkelSize", "int"),
                  ("DObjGetRadius", "float"), ("DObjGetRotTransArray", "uint64")]:
    case(name, ([obj(counts, pose=p)] for counts in many for p in (0, POSE, 0x140001000)), ret)
for name in ("DObjSkelExists", "DObjSkelExistsConst"):
    case(name, ([obj((2,), timestamp=t, pose=p), query]
                for t in (0, -1, 21) for p in (0, POSE) for query in (0, -1, 21)), "int")
case("DObjCreateSkel", ([OBJ, p, t] for p in (0, POSE, 0x140001000) for t in (0, -1, 27)))
for name in ("DObjSkelClear", "DObjSkelReset", "DObjClearSkel", "DObjUnlock"):
    case(name, ([rng.randbytes(0xB0)] for _ in range(12)))
for name in ("DObjGetSetBones", "DObjGetHidePartBits"):
    case(name, ([rng.randbytes(0xB0), EMPTY] for _ in range(12)))
case("DObjSetHidePartBits", ([OBJ, rng.randbytes(24)] for _ in range(12)))
masks = (EMPTY, FULL, STRIPES, rng.randbytes(24))
bones = (0, 1, 7, 31, 32, 33, 63, 64, 100, 158, 191)
for name, ret in (("DObjSkelIsBoneUpToDate", "int"), ("DObjClearBoneSetBit", "void")):
    case(name, ([obj((192,), skel=mask), bone] for mask in masks for bone in bones), ret)
case("DObjSkelAreBonesUpToDate", ([obj((192,), skel=have), want] for have in masks for want in masks), "int")
for name, ret in (("DObjSetRotTransIndex", "int"), ("DObjSetSkelRotTransIndex", "bool")):
    case(name, ([obj((192,), anim=have), want, bone] for have in masks for want in masks for bone in bones), ret)

pos = floats(7.25, -0.0, -3.75)
angles = [0, floats(0, 0, 0), floats(0, 90, 0), floats(-90, 0, 0), floats(-32, 180.125, 17)]
angles.extend(floats(*(rng.uniform(-720, 720) for _ in range(3))) for _ in range(16))
case("DObjSetTrans", ([rng.randbytes(32), rng.randbytes(12)] for _ in range(32)))
case("DObjSetLocalTagInternal", ([obj((192,), pose=p), pos, a, bone]
                                 for p in (0, POSE) for a in angles for bone in (0, 191)))
for name in ("DObjSetLocalTag", "DObjSetControlTagAngles", "DObjSetLocalBoneIndex"):
    which = (0, 31, 32, 191) if name == "DObjSetLocalBoneIndex" else (0, 31, 32, 191, 254, 255)
    case(name, ([obj((192,), anim=anim), requested, bone] + ([] if name == "DObjSetControlTagAngles" else [pos]) + [a]
                for a in angles[:5] for bone in which for anim in (EMPTY, FULL) for requested in (FULL, EMPTY)),
         "int" if name == "DObjSetLocalBoneIndex" else "void")

case("Phys_GetCenterOfMassFromDObj", (sample(hierarchy(counts, coll=coll), obj(counts, hidden=h), OUT)
                                     for counts in not_empty for coll in (False, True) for h in (EMPTY, FULL)))
case("Phys_GetTunnelTraceOffsetFromCollmap", (sample(hierarchy(coll=True, brush=b), COLL, OUT, size)
                                              for b in (False, True) for size in (0, OUT)))
case("Phys_GetTunnelTraceOffsetFromDObj", (sample(hierarchy(counts, coll=coll, brush=b), obj(counts), OUT, size)
                                           for counts in not_empty for coll in (False, True) for b in (False, True)
                                           for size in (0, OUT)))
