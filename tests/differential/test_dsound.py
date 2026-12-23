"""groupvoice/dsound_play.cpp and dsound_record.cpp: the PC voice chat's DirectSound code (Store 14020B6A0-14020C320).

One table of stubs stands for every DirectSound object (their methods are told apart by slot, as the interfaces of the
playing and the recording buffer never meet in one function); each call is logged with its integer arguments, structures
with their contents, and answers from a table of results by slot. The sample, the buffers and the exe's settings are in
compared memory.
"""
import random
import struct

from unicorn import x86_const as X

import fake_d3d9 as D

SAMPLE, OBJECT, SETTINGS = D.OBJECTS + 0x1000, D.OBJECTS + 0x1100, D.OBJECTS + 0x1200
OTHER, MEMORY1, MEMORY2, INPUT = D.OBJECTS + 0x1180, D.OBJECTS + 0x4000, D.OBJECTS + 0x14000, D.OBJECTS + 0x24000
FAIL = 0x88780078  # DSERR_NODRIVER
rng = random.Random(2011)
BYTES = rng.randbytes(0x180)


def words(mu, at, count):
    return struct.unpack(f"<{count}I", bytes(mu.mem_read(at, 4 * count)))


def format_text(mu, at):
    return bytes(mu.mem_read(at, 18)).hex()


def world(methods, sample=b"", results=None, **settings):
    """methods: {slot: (name, what)}, what being the integer arguments' count or a function (mu) that logs and writes the
    results; results: {slot: HRESULT}; settings: writes by name (see SETTING)."""
    results = results or {}

    def run(w):
        D.make_device(w)
        m = w.m
        stubs = m.com_stubs("DirectSound", 24)
        w.write(OBJECT, struct.pack("<Q", OBJECT + 0x700) + bytes(8))
        w.write(OTHER, struct.pack("<Q", OBJECT + 0x700) + bytes(8))
        w.write(OBJECT + 0x700, struct.pack("<24Q", *stubs))
        for slot in range(24):
            name, what = methods.get(slot, (None, None))

            def method(mu, slot=slot, name=name, what=what):
                assert name, f"DirectSound method {slot} called"
                who = {OBJECT: "a", OTHER: "b"}.get(mu.reg_read(X.UC_X86_REG_RCX), "?")
                if callable(what):
                    what(mu, f"{who}.{name}", results.get(slot, 0))
                else:
                    D.log_line(mu, f"{who}.{name} " + " ".join(f"{D._arg(mu, i) & 0xFFFFFFFF:#x}" for i in range(what)))
                mu.reg_write(X.UC_X86_REG_RAX, results.get(slot, 0))
            m.on_import(f"DirectSound#{slot}", method)
        w.write(SAMPLE, sample.ljust(0x50, b"\0"))
        w.write(MEMORY1, b"\x11" * 0x180)
        w.write(MEMORY2, b"\x22" * 0x180)
        w.write(INPUT, BYTES)
        defaults = {"playing": 1, "recording": 1, "active": 1, "ds": OBJECT, "capture": OBJECT, "current": SAMPLE,
                    "rates": (320, 10000, 6000, 0.01, 0.01), "capture_size": 51200, "rate": 8192, "channels": 1,
                    "buffer_size": 51200}
        for name, value in {**defaults, **settings}.items():
            at, fmt = SETTING[name]
            w.write(at, struct.pack(fmt, *(value if isinstance(value, tuple) else (value,))))
    return run


SETTING = {"playing": (0x14489A828, "<B"), "recording": (0x14489BD40, "<B"), "active": (0x14489BD41, "<B"),
           "ds": (0x14489A820, "<Q"), "capture": (0x14489C348, "<Q"), "current": (0x14489C350, "<Q"),
           "rates": (0x140560154, "<iii2f"), "capture_size": (0x140560168, "<I"), "rate": (0x14056016C, "<i"),
           "channels": (0x140560174, "<i"), "buffer_size": (0x140560150, "<I")}


def sample(capture=0, buffer=OBJECT, size=51200, last_read=0, write=0, last_write=0, filled=51200, stop=-1, last_play=0,
           queued=0, rate=8192, channels=1, playing=0, speed=2):
    return struct.pack("<QQIIIIIiIiiiiiiBxxxiB", capture, buffer, size, last_read, write, last_write, filled, stop,
                       last_play, queued, 0x3333, rate, 16, 0x80, channels, playing, 7, speed)


CASES = []


def case(name, inputs, ret="int", fakes=None, imports=None, observe=None):
    CASES.append({"name": name, "ret": ret, "builds": ["iw5mp_ship"], "fakes": fakes or {}, "imports": imports or {},
                  "inputs": inputs, "observe": observe or {}})


def write(va, data):
    D.STATE["machine"].program_write(va, data)


# ---- playing
def direct_sound_create(m, mu):
    out, result = mu.reg_read(X.UC_X86_REG_RDX), words(mu, SETTINGS, 1)[0]
    D.log_line(mu, f"DirectSoundCreate8 {mu.reg_read(X.UC_X86_REG_RCX):#x} {out:#x} {mu.reg_read(X.UC_X86_REG_R8):#x}")
    if not result >> 31:
        write(out, struct.pack("<Q", OTHER))
    mu.reg_write(X.UC_X86_REG_RAX, result)


def init_world(done, created, level):
    base = world({6: ("SetCooperativeLevel", 2)}, b"", {6: level}, playing=done)
    return lambda w: (base(w), w.write(SETTINGS, struct.pack("<I", created)))


case("DSound_Init", [{"args": [1, 0x1234], "setup": init_world(d, c, l)} for d in (0, 1) for c in (0, 1, FAIL)
                     for l in (0, FAIL)], imports={"dsound.dll!#11": (direct_sound_create, 0)})


def create_buffer(mu, name, result):
    size, flags, length, reserved, fmt = struct.unpack("<IIIIQ", bytes(mu.mem_read(D._arg(mu, 0), 24)))
    D.log_line(mu, f"{name} {size:#x} {flags:#x} {length:#x} {reserved:#x} [{format_text(mu, fmt)}] "
                   f"{bytes(mu.mem_read(D._arg(mu, 0) + 24, 16)).hex()} {D._arg(mu, 2):#x}")
    write(D._arg(mu, 1), struct.pack("<Q", OTHER))  # failing too: else the original crashes (bugs.tsv B0039)


case("DSound_NewSample", [
    {"args": [], "setup": (lambda base, s: lambda w: (base(w), w.write(SETTINGS, struct.pack("<Q", s))))(
        world({2: ("Release", 0), 3: ("CreateSoundBuffer", create_buffer)}, sample(buffer=0, rate=rate, channels=channels),
              {3: result}, playing=inited, buffer_size=size), got)}
    for inited in (0, 1) for got in (0, SAMPLE) for result in (0, FAIL)
    for rate, channels, size in ((8192, 1, 51200), (44100, 2, 0x12345), (-1, 0x18001, 0))], "uint64",
     {"sub_14020C180": D.logged("sub_14020C180", "", lambda mu: struct.unpack("<Q", bytes(mu.mem_read(SETTINGS, 8)))[0])})


def position(play):
    def run(mu, name, result):
        D.log_line(mu, name)
        write(D._arg(mu, 0), struct.pack("<I", play))
        write(D._arg(mu, 1), struct.pack("<I", 0x999))
    return run


def play_world(sample_bytes, play, play_result=0, **settings):
    return world({4: ("GetCurrentPosition", position(play)), 12: ("Play", 3), 13: ("SetCurrentPosition", 1),
                  17: ("SetFrequency", 1), 18: ("Stop", 0)}, sample_bytes, {12: play_result}, **settings)


PLAY = [play_world(sample(queued=q, last_play=77, speed=1), 200, r) for q in (0, 5999, 6000, 6001) for r in (0, FAIL)]
PLAY += [play_world(sample(playing=1, queued=q, speed=s, last_play=100, rate=rate), 300)
         for q in (-5, 0, 1, 200, 201, 319, 320, 5999, 6000, 6001, 10000, 10001) for s in (0, 1, 2, 3)
         for rate in (8192, 44101, -7)]
PLAY += [play_world(sample(playing=1, queued=9000, stop=stop, last_play=last, filled=f), play)
         for last, play in ((100, 300), (300, 300), (50000, 200)) for stop in (0, 100, 101, 200, 250, 300, 301, 50000, 50001)
         for f in (51200, 50500)]
PLAY += [play_world(sample(playing=1, queued=700, last_play=last, filled=f), play) for last, play, f in
         ((51000, 100, 51200), (51000, 499, 51200), (51000, 500, 51200), (0x80000010, 5, 51200), (5, 0x80000010, 51200))]
PLAY += [play_world(sample(playing=1, queued=9000, stop=200, last_play=100), 300, playing=0),
         play_world(sample(playing=1, queued=20000, last_play=1), 2, rates=(1, 2, 3, 0.25, 1.5))]
case("DSound_PlayFrame", [{"args": [SAMPLE], "setup": s} for s in PLAY], "void")
case("DSound_StopSample", [{"args": [SAMPLE], "setup": play_world(sample(playing=p, stop=5), 0, playing=i)}
                           for p in (0, 1) for i in (0, 1)], "bool")
case("DSound_Shutdown", [{"args": [], "setup": world({2: ("Release", 0)}, playing=i)} for i in (0, 1)], "void")


def lock(pieces, first):
    """Lock's logging and results; first: the index of its first out-parameter."""
    def run(mu, name, result):
        D.log_line(mu, f"{name} {D._arg(mu, 0) & 0xFFFFFFFF:#x} {D._arg(mu, 1) & 0xFFFFFFFF:#x} {D._arg(mu, 6) & 0xFFFFFFFF:#x}")
        (data1, bytes1), (data2, bytes2) = pieces
        write(D._arg(mu, 2), struct.pack("<Q", data1))
        write(D._arg(mu, 3), struct.pack("<I", bytes1))
        write(D._arg(mu, 4), struct.pack("<Q", data2))
        write(D._arg(mu, 5), struct.pack("<I", bytes2))
    return run


def unlock(mu, name, result):
    D.log_line(mu, f"{name} {D._arg(mu, 0):#x} {D._arg(mu, 1) & 0xFFFFFFFF:#x} {D._arg(mu, 2):#x} {D._arg(mu, 3) & 0xFFFFFFFF:#x}")


PIECES = [((MEMORY1, 0x140), (0, 0)), ((MEMORY1, 0x100), (MEMORY2, 0x40)), ((0, 0x20), (MEMORY2, 0x30)), ((0, 0), (0, 0)),
          ((MEMORY1, 0), (MEMORY2, 1))]
ADD = [(sample(size=0x1000, write=w, filled=f, queued=q, playing=p), size, pieces, lr, ur, 1)
       for w, f, q in ((0, 0, 0), (0xF00, 0x1000, 0x800), (0xFFF, 0xF80, 0xFF0), (0x80, 0xFFF, 0x1000), (3, 0x1001, 0x2000))
       for p in (0, 1) for size in (0, 0x140) for pieces in PIECES[:3] for lr, ur in ((0, 0),)]
ADD += [(sample(size=0x1000, filled=0x10, queued=0x20), 0x140, pieces, lr, ur, inited) for pieces in PIECES
        for lr, ur in ((0, 0), (FAIL, 0), (0, FAIL)) for inited in (0, 1)]
ADD += [(sample(size=0x1000, filled=0x10), -4, PIECES[0], 0, 0, 1)]
case("DSound_AddSamples", [{"args": [SAMPLE, INPUT, size], "setup": world(
    {11: ("Lock", lock(pieces, 2)), 19: ("Unlock", unlock)}, s, {11: lr, 19: ur}, playing=inited)}
    for s, size, pieces, lr, ur, inited in ADD])


# ---- recording
case("DSoundRecord_DestroySample", [{"args": [SAMPLE], "setup": world({2: ("Release", 0)}, sample(buffer=b), recording=i)}
                                    for b in (0, OBJECT) for i in (0, 1)])
case("DSoundRecord_Shutdown", [{"args": [], "setup": world({2: ("Release", 0)}, capture=c)} for c in (0, OBJECT)], "void")


def capture_position(read):
    def run(mu, name, result):
        D.log_line(mu, name)
        write(D._arg(mu, 0), struct.pack("<I", 0x888))
        write(D._arg(mu, 1), struct.pack("<I", read))
    return run


RECORDER = 0x14020BC20  # the address the game itself puts there; observed and left out


def record_world(sample_bytes, read, pieces=PIECES[1], results=None, **settings):
    base = world({2: ("Release", 0), 4: ("GetCurrentPosition", capture_position(read)), 8: ("Lock", lock(pieces, 2)),
                  11: ("Unlock", unlock)}, sample_bytes, results, **settings)
    return lambda w: (base(w), w.write(0x14489BD48, struct.pack("<Q", RECORDER)))


def recorded(mu):
    D.log_line(mu, "recorded [" + " ".join(f"{v:#x}" for v in struct.unpack(
        "<QIIiiBxxxii", bytes(mu.mem_read(mu.reg_read(X.UC_X86_REG_RCX), 0x24)))) + "]")


RECORD = [record_world(sample(OTHER, last_read=100), 500, **{k: 0}) for k in ("recording", "active", "current")]
RECORD += [record_world(sample(OTHER, last_read=100), 500, results={4: r}, capture=c) for r in (FAIL, 1, 0x80004005)
           for c in (0, OBJECT)]
RECORD += [record_world(sample(OTHER, last_read=last), read, channels=c) for c in (-1, 1, 2, 3) for last, read in
           ((100, 100), (100, 103), (100, 104), (100, 500), (50000, 3), (50000, 7), (0, 0x80000006))]
RECORD += [record_world(sample(OTHER, last_read=51000, size=51200), 600, p, {8: r}, channels=c) for p in PIECES
           for r in (0, FAIL) for c in (1, 2)]
case("DSoundRecord_Frame", [{"args": [], "setup": s} for s in RECORD], "void", {RECORDER: recorded})


def create_capture(mu, name, result):
    size, flags, length, reserved, fmt, effects = struct.unpack("<IIIIQI", bytes(mu.mem_read(D._arg(mu, 0), 28)))
    D.log_line(mu, f"{name} {size:#x} {flags:#x} {length:#x} {reserved:#x} [{format_text(mu, fmt)}] {effects:#x} "
                   f"{bytes(mu.mem_read(D._arg(mu, 0) + 32, 8)).hex()} {D._arg(mu, 2):#x}")
    if not result >> 31:
        write(D._arg(mu, 1), struct.pack("<Q", OTHER))


case("DSoundRecord_Start", [
    {"args": [SAMPLE if given else 0], "setup": world(
        {3: ("CreateCaptureBuffer", create_capture), 9: ("Start", 1)}, sample(has, last_read=9, size=5), {3: c, 9: s},
        recording=inited, active=0, current=0, rate=rate, channels=channels)}
    for given in (0, 1) for inited in (0, 1) for has in (0, OTHER) for c in (0, FAIL) for s in (0, 1, FAIL)
    for rate, channels in ((8192, 1), (44100, 2))])
case("DSoundRecord_Stop", [
    {"args": [SAMPLE], "setup": world({2: ("Release", 0), 10: ("Stop", 0)}, sample(has), {10: s, 2: r}, recording=i)}
    for has in (0, OBJECT) for i in (0, 1) for s in (0, FAIL) for r in (0, 1, 0x80000000)])
