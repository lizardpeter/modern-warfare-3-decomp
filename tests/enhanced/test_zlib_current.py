"""P0041 (B0041): zlib 1.4 behind the game's zlib functions.

Every stream the original reads, the enhanced one reads to the same bytes with the same results, in pieces of any size, from
the game's own allocator and from a caller's buffer; damaged streams fail in both. What the enhanced one compresses, the original
reads. A buffer too small for the stream is an error where the original wrote past its end.
"""
import random
import struct
import zlib

from persistent import Machine

BUILDS = ["iw5mp_ship"]
PATCH = "P0041"

STREAM_END, MEMORY_ERROR = 1, (1 << 32) - 4
SETUP = 0x140113B50        # Zip_InitThreadMemory(z_stream *, buffer, size)
HEADER = 0x210
GAME_BUFFER = 0x20000      # what the game gives it everywhere
GUARD = b"\x5A" * 4096


class Stream:
    def __init__(self, ctx, enhanced):
        self.m, self.enhanced = Machine(ctx), enhanced
        m = self.m
        self.z, self.source, self.target, self.version = m.alloc(80), m.alloc(1 << 18), m.alloc(1 << 18), m.string(b"1.1.4")
        self.buffer = m.alloc(GAME_BUFFER + len(GUARD))

    def call(self, name, *args):
        return self.m.call(self.m.library(f"zlib_{name}", self.enhanced), *args) & 0xFFFFFFFF

    def start(self, buffer=None):
        self.m.write(self.z, bytes(80))
        if buffer:
            self.m.write(self.buffer, bytes(buffer) + GUARD)
            self.m.call(SETUP, self.z, self.buffer, buffer)

    def pump(self, name, data, ist, ost, flush):
        m, p, w, results = self.m, 0, 0, []
        m.write(self.source, data or b"\0")
        for _ in range(5000):
            n = min(ist, len(data) - p)
            m.u64(self.z, self.source + p), m.u32(self.z + 8, n)
            m.u64(self.z + 16, self.target + w), m.u32(self.z + 24, ost)
            r = self.call(name, self.z, flush(p + n >= len(data)))
            p, w = p + n - m.r32(self.z + 8), w + ost - m.r32(self.z + 24)
            results.append(r)
            if r and r != (1 << 32) - 5 or n == 0 and p >= len(data) and flush(True) != 4:
                break
        return r, m.read(self.target, w) if w else b"", m.r32(self.z + 12), m.r32(self.z + 28)

    def inflate(self, data, copy="", ist=1 << 18, ost=1 << 17, buffer=None, bits=15):
        self.start(buffer)
        error = self.call("inflateInit2_", self.z, bits, self.version, 80)
        if error:
            return error, b"", 0, 0
        out = self.pump("inflate" + copy, data, ist, ost, lambda last: 2)  # Z_SYNC_FLUSH, as every caller
        assert self.call("inflateEnd", self.z) == 0
        if buffer:
            assert self.m.read(self.buffer + buffer, len(GUARD)) == GUARD, "wrote past the buffer"
            assert self.m.r32(self.buffer) == 0, "blocks left in the buffer"
        return out


def texts():
    rnd = random.Random(11)
    return [b"", b"x", b"map mp_seatown " * 900, bytes(rnd.randrange(256) for _ in range(9000)),
            b"".join(b"%d " % (i * i) for i in range(9000)), b"\0" * 60000]


def compress(data, level=9, bits=15, strategy=0):
    c = zlib.compressobj(level, 8, bits, 8, strategy)
    return c.compress(data) + c.flush()


def check_inflate(ctx):
    old, new = Stream(ctx, False), Stream(ctx, True)
    for i, text in enumerate(texts()):
        for options in ({}, {"level": 0}, {"strategy": 4}, {"bits": 9}):
            data = compress(text, **options)
            for copy in ("", "_2"):
                for ist, ost in ((1 << 18, 1 << 17), (977, 4001), (4096, 1 << 17)):
                    for buffer in (None, GAME_BUFFER):
                        got = new.inflate(data, copy, ist, ost, buffer)
                        assert got == (STREAM_END, text, len(data), len(text)), (i, options, copy, ist, got[0], got[2:])
                assert old.inflate(data, copy, 977, 4001) == got
    raw = compress(texts()[2], bits=-15)
    assert new.inflate(raw + b"\0", "_2", bits=-15)[:2] == (STREAM_END, texts()[2])  # a zip's member


def check_damaged(ctx):
    rnd, old, new = random.Random(3), Stream(ctx, False), Stream(ctx, True)
    for i in range(150):
        data = bytearray(compress(texts()[2 + i % 3][:4000], strategy=(0, 4)[i % 2]))
        for _ in range(2):
            data[rnd.randrange(len(data))] = rnd.randrange(256)
        a, b = old.inflate(bytes(data)), new.inflate(bytes(data), buffer=GAME_BUFFER)
        # which error can differ: the original may wait for more input where zlib 1.4 already sees the damage
        assert (a[0] == STREAM_END) == (b[0] == STREAM_END), (i, a[0], b[0])
        assert a[0] != STREAM_END or a[1] == b[1]


def check_buffer_too_small(ctx):
    new, data = Stream(ctx, True), compress(texts()[4])
    for size in (HEADER, HEADER + 100, 0x1000, 0x8000):
        got = new.inflate(data, buffer=size, ost=5000)
        assert got[0] == MEMORY_ERROR, (hex(size), got[0])


def check_deflate(ctx):
    old, new = Stream(ctx, False), Stream(ctx, True)
    for text in texts():
        for ist, ost, flush in ((1 << 18, 1 << 17, 0), (8192, 1 << 17, 2), (500, 300, 1)):
            new.start()
            assert new.call("deflateInit_", new.z, 9, new.version, 80) == 0
            result, data, _, _ = new.pump("deflate", text, ist, ost, lambda last: 4 if last else flush)
            assert result == STREAM_END and new.call("deflateEnd", new.z) == 0
            assert old.inflate(data, "_2")[:2] == (STREAM_END, text)


def check_wrong_arguments(ctx):
    for enhanced in (False, True):
        s = Stream(ctx, enhanced)
        s.start()
        got = [s.call("inflateInit2_", *a) for a in ((s.z, 15, 0, 80), (s.z, 15, s.version, 88), (0, 15, s.version, 80),
                                                    (s.z, 15, s.m.string(b"2.0"), 80))]
        got += [s.call("inflate", 0, 2), s.call("inflateEnd", 0), s.call("deflateInit_", 0, 1, s.version, 80)]
        got = [struct.unpack("<i", struct.pack("<I", g))[0] for g in got]
        assert got == [-6, -6, -2, -6, -2, -2, -2], (enhanced, got)


CHECKS = [check_inflate, check_damaged, check_buffer_too_small, check_deflate, check_wrong_arguments]
