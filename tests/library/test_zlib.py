"""zlib 1.1.4: both copies of the inflate code, and the deflate code, on whole streams."""
import random
import zlib

import build
from replay import RSP, X, Replay

LIBRARIES = ("zlib",)
Z_STREAM = 80   # the game's z_stream has no `reserved` field
OPAQUE, STATE = 64, 40
# deflate_state: the fields lm_init and deflateParams set from the level
LEVEL, GOOD, LAZY, NICE, CHAIN, DATA_TYPE = 164, 172, 160, 176, 156, 48
CONFIGURATION = [(0, 0, 0, 0), (4, 4, 8, 4), (4, 5, 16, 8), (4, 6, 32, 32), (4, 4, 16, 16), (8, 16, 32, 32), (8, 16, 128, 128),
                 (8, 32, 128, 256), (32, 128, 258, 1024), (32, 258, 258, 4096)]


def stream_size(register, level=None):
    """Upstream's z_stream is 88 bytes, and its init functions check that; and the game's deflateInit2_ always uses level 1
    (what its callers pass, built in by link-time code generation), where the source, with FASTEST, does so for any."""
    def fix(m):
        if register is None:
            m.u64(m.mu.reg_read(RSP) + 8 + 8 * 7, 88)
        else:
            m.mu.reg_write(register, 88)
    return fix


def run(exe, build_id, functions, address):
    m = Replay(exe, build.build(*LIBRARIES), functions)
    at = lambda name, copy=0: address[name][copy]  # noqa: E731
    m.before = {va: stream_size(r) for name, r in (("inflateInit2_", X.UC_X86_REG_R9), ("inflateInit_", X.UC_X86_REG_R8),
                                                  ("deflateInit_", X.UC_X86_REG_R9), ("deflateInit2_", None))
                for va in address.get(name, ())}
    rnd = random.Random(5)
    z, source, target, version = m.alloc(128), m.alloc(1 << 18), m.alloc(1 << 19), m.string(b"1.1.4")
    texts = [b"", b"a", b"hello hello hello " * 200, bytes(rnd.randrange(256) for _ in range(5000)),
             b"".join(b"%d," % (i * i) for i in range(4000)), bytes(rnd.choice(b"abcd") for _ in range(20000)), b"\0" * 30000]

    def pump(step, data, ist, ost, flush=lambda last: 0):
        """Feed a stream in pieces: (last result, output)."""
        m.write(source, data or b"\0")
        p = w = 0
        for _ in range(6000):
            n = min(ist, len(data) - p)
            m.u64(z, source + p), m.u32(z + 8, n), m.u64(z + 16, target + w), m.u32(z + 24, ost)
            r = m.call(step, z, flush(p + n >= len(data))) & 0xFFFFFFFF
            p, w = p + n - m.r32(z + 8), w + ost - m.r32(z + 24)
            if r or n == 0 and p >= len(data) and flush(True) == 0:
                break
        return r, m.read(target, w) if w else b""

    def compress(data, level=6, strategy=0, bits=15):
        c = zlib.compressobj(level, 8, bits, 8, strategy)
        return c.compress(data) + c.flush()

    def inflate(copy, data, ist=5000, ost=1 << 18, bits=15):
        m.write(z, bytes(128))
        m.call(at("inflateInit2_"), z, bits, version, Z_STREAM)
        result = pump(at("inflate", copy), data, ist, ost)
        m.call(at("inflateEnd"), z)
        return result

    for copy in range(len(address["inflate"])):
        for i, text in enumerate(texts):
            for options in ({}, {"level": 0}, {"strategy": 4}, {"bits": 9}, {"strategy": 2}):
                if i in (3, 6) and options.get("strategy") == 2:
                    continue
                data = compress(text, **options)
                assert inflate(copy, data, (len(data) + 1, 997, 61)[i % 3], (1 << 18, 4001, 700)[i % 3]) == (1, text)
        for i in range(40):  # damaged streams
            data = bytearray(compress(texts[2 + i % 3][:3000], strategy=(0, 4, 2)[i % 3]))
            for _ in range(3):
                data[rnd.randrange(len(data))] = rnd.randrange(256)
            inflate(copy, bytes(data))
        inflate(copy, compress(texts[2], bits=-15), bits=-15)
    m.write(z, bytes(128))
    m.call(at("inflateInit_"), z, version, Z_STREAM)

    if "deflateInit2_" in address:
        for i, text in enumerate(texts):
            for level, bits, memory, strategy, ist, ost, flush in (
                    (6, 15, 8, 0, 1 << 18, 1 << 19, 0), (1, 15, 9, 0, 3000, 900, 1), (0, 15, 8, 0, 7000, 5000, 2),
                    (9, 12, 1, 0, 1 << 18, 1 << 19, 0), (6, -15, 8, 1, 4096, 1 << 19, 3), (3, 9, 3, 2, 1 << 18, 300, 0),
                    (4, 15, 8, 0, 1 << 18, 1 << 19, 0)):
                m.write(z, bytes(128))
                assert not m.call(at("deflateInit2_"), z, level, 8, bits, memory, strategy, version, Z_STREAM) & 0xFFFFFFFF
                # the level is always 1: the code for the others is still there, reached by setting the state
                state = m.r64(z + STATE)
                for field, v in zip((GOOD, LAZY, NICE, CHAIN), CONFIGURATION[level]):
                    m.u32(state + field, v)
                m.u32(state + LEVEL, level)
                if i % 2:
                    m.write(state + DATA_TYPE, b"\x02")  # Z_UNKNOWN: set_data_type decides
                result, data = pump(at("deflate"), text, ist, ost, lambda last: 4 if last else flush)
                assert result == 1 and zlib.decompressobj(bits).decompress(data) == text
                m.call(at("deflateEnd"), z)
        m.call(at("deflateInit_"), z, 6, version, Z_STREAM)
        m.call(at("deflateEnd"), z)
    m.write(source, texts[4])
    if "crc32" in address:
        for crc, p, n in ((0, source, 5000), (0x1234, source + 1, 77), (0, 0, 0)):
            m.call(at("crc32"), crc, p, n)
    return m
