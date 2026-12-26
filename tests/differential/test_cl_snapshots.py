"""Store snapshot rings and clip playback time corrections, including both HUD lists."""
from itertools import product
import random
import struct

from unicorn import x86_const as X

CL, PLAYBACK, PING = 0x140E1ED70, 0x142000000, 0x1448DA97C
OBJ, TREE, ANIMS = 0x30000000, 0x30000010, 0x30000020
FILM, SEGMENT = 1000, 125
EMPTY = b"\xA5" * 0x33F3C
rng = random.Random(0xC6330)


def playback(w, offset=-1, mode=0):
    w.ptr(0x1408294B8, PLAYBACK)
    w.u32(0x1411038F0, 2)
    w.u8(0x141103900, 1)
    w.write(PLAYBACK + 0x51E548, struct.pack("<5i", 375, 1180, offset, FILM, SEGMENT))
    # Tree absent, resident, or no DObj. Index 3 uses the Store's config-string base for animations.
    w.alloc(struct.pack("<QQQQ", TREE if mode in (1, 2) else 0, 0, ANIMS, 0))
    w.alloc(bytes([mode]))
    w.u32(0x141169A80 + (0xE61 + 3) * 4, 9)
    w.write(0x14116D710 + 9, b"clip_test\0")


def object_for_entity(mu):
    return OBJ if mu.mem_read(ANIMS, 1)[0] else 0


def set_tree(mu):
    obj, tree = mu.reg_read(X.UC_X86_REG_RCX), mu.reg_read(X.UC_X86_REG_RDX)
    mu.mem_write(obj, struct.pack("<Q", tree))


ANIMATION = {"Com_GetClientDObj": object_for_entity, "XAnimCreateSimpleTree": lambda mu: TREE,
             "DObjSetTree": set_tree, "XAnimIsLooped": lambda mu: mu.mem_read(ANIMS, 1)[0] & 1}
CALLS = {"Com_GetClientDObj": "ii", "CL_GetConfigString": "i", "XAnimCreateSimpleTree": "s",
         "DObjSetTree": "qq", "XAnimIsLooped": "qi"}


def fx():
    for birth, delay, duration in product([0, 600, 800, 900, 999, 1000, 1001, 1200], [0, 100, 300], [0, 100, 200]):
        yield dict(args=[struct.pack("<i", n) for n in (birth, delay, duration)], setup=playback)


def hud(kind, time):
    buf = bytearray(rng.randbytes(0xA8))
    struct.pack_into("<i", buf, 0, kind)
    for index, duration in ((0x1C, 75), (0x38, 100), (0x58, 140)):
        struct.pack_into("<ii", buf, index, time, duration)
    struct.pack_into("<i", buf, 0x78, time)
    struct.pack_into("<4i", buf, 0x90, time, 16, 55, 80)
    return bytes(buf)


def elements():
    for kind, time in product(range(14), [0, 500, 900, 925, 965, 999, 1000, 1050, 1125, 1220]):
        yield dict(args=[1200, 375, 3, hud(kind, time)], setup=playback)


def player(time):
    buf = bytearray(rng.randbytes(0x330C))
    struct.pack_into("<i", buf, 0x57C, time)
    for i in range(62):
        start = 0xA38 + i * 0xA8
        buf[start:start + 0xA8] = hud(i % 14, rng.choice([0, 700, 900, 992, 1000, 1001, 1220]))
    return bytes(buf)


def entity(kind, time, duration):
    buf = bytearray(rng.randbytes(0x100))
    struct.pack_into("<ii", buf, 0, 42, kind)
    struct.pack_into("<ii", buf, 0x10, time, duration)
    struct.pack_into("<ii", buf, 0x34, time + 30, duration + 25)
    struct.pack_into("<4i", buf, 0x54, time, 0, 3, time)
    struct.pack_into("<i", buf, 0x68, time)
    struct.pack_into("<i", buf, 0x74, time)
    return bytes(buf)


def entities():
    for kind, time, duration in product([0, 1, 2, 4, 6, 0x61], [-1, 0, 200, 800, 999, 1000, 1100, 1800],
                                        [0, 300, 400, 1120]):
        yield dict(args=[0, 1200, 375, entity(kind, time, duration)],
                   setup=lambda w, m=rng.randrange(5): playback(w, mode=m))
    for mode in range(5):
        yield dict(args=[0, 1200, 375, entity(6, 250, 2000)], setup=lambda w, m=mode: playback(w, mode=m))


def clips():
    for offset, count in product([-1, 0, 500, 2600], [0, 1, 6]):
        buf = player(1175) + struct.pack("<5i", 8, 44, 1200, count, 0)
        buf += b"".join(entity(k, 700, 830) for k in (0, 1, 4, 6, 0x61, 9))
        yield dict(args=[0, buf], setup=lambda w, o=offset: playback(w, offset=o, mode=3))


def snapshot(number=300, age=0, flags=0, valid=1, ent_age=7, client_age=5, ents=6, clients=4, ping=61,
             stats=(90, 35, 180, 4, 3), clip=False):
    def setup(w):
        w.u32(CL + 0x3320, number + age)
        w.write(CL + 0xD308, struct.pack("<4i", 16, 15, 9600, 288))
        w.write(CL + 0x3418, struct.pack("<ii", 9598 + ent_age, 287 + client_age))
        record = CL + 0xD3D8 + (number & 15) * 0x333C
        w.write(record, struct.pack("<iii", 1184, 1, 2))
        w.u32(record + 0x3308, 0xABCDEF)
        w.write(record + 0x330C, struct.pack("<12i", valid, flags, 1200, number, -1, ping, 47,
                                             ents, clients, 9598, 287, 65))
        w.write(PING, struct.pack("<5I", *stats))

        # Exercise both wraps. Leave the middle of a capped copy zero, with distinctive last records.
        for i in sorted({0, 1, 2, 3, 4, 5, 766, 767}):
            base = 0x141190A54 + 256 * i if flags & 8 else CL + 0x40798 + 256 * ((9598 + i) % 9600)
            w.write(base, struct.pack("<ii", 500 + i, i % 5))
            w.u32(base + 0x74, 1100)
            w.u32(base + 0xFC, 200 + i)
        for i in [0, 1, 2, 3, 16, 17]:
            base = CL + 0x298798 + 172 * ((287 + i) % 288)
            w.u32(base, 51 + i)
            w.u32(base + 0xA8, 19 + i)

        if clip:
            playback(w)
        else:
            w.u32(0x1411038F0, 0)
    return dict(args=[0, number, EMPTY], setup=setup)


def snapshots():
    for age in [-1, 0, 15, 16, 17]:
        yield snapshot(age=age)
    yield snapshot(valid=0)
    for ent_age, client_age in [(9599, 287), (9600, 1), (1, 288)]:
        yield snapshot(ent_age=ent_age, client_age=client_age)
    for flags, (ents, clients) in product([0, 8], [(0, 0), (1, 1), (10, 4), (769, 19)]):
        yield snapshot(flags=flags, ents=ents, clients=clients)
    for number, ping in product([299, 300], [0, 1, 72, 73, 500, 501, 999, 2000, -1]):
        yield snapshot(number=number, ping=ping)
    yield snapshot(stats=(0, 0xFFFFFFFF, 0, 0, 0))
    yield snapshot(clip=True)
    yield snapshot(flags=8, clip=True)


def case(name, inputs, ret="void", **kwargs):
    return dict(name=name, ret=ret, builds=["iw5mp_ship"], inputs=list(inputs), **kwargs)


CASES = [
    case("CL_Demo_AdjustFxTimeInternal", fx()),
    case("CL_Demo_AdjustTimeForPlayerStateHudElement", elements()),
    case("CL_Demo_AdjustTimeForPlayerState", [dict(args=[1200, 375, player(t)], setup=playback)
                                               for t in [-1, 0, 700, 825, 826, 1190, 1200, 1201]]),
    case("CL_Demo_AdjustTimeForEntityState", entities(), fakes=ANIMATION, observe=CALLS),
    case("CL_Demo_AdjustTimeForClipPlayback", clips(), fakes=ANIMATION,
         observe={**CALLS, "CL_Demo_AdjustTimeForPlayerState": "ii", "CL_Demo_AdjustTimeForEntityState": "iii"}),
    case("CL_GetSnapshot", snapshots(), "int", fakes={"Com_Error": lambda mu: None},
         observe={"Com_Error": "is", "CL_Demo_AdjustTimeForClipPlayback": "i"}),
]
