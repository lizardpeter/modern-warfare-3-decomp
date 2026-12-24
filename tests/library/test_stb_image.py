"""stb_image 1.29: the game's copy of the JPEG reader, on whole and damaged pictures.

The game added stbi_jpeg_load_from_memory_swizzle, which calls every other function here; its two callbacks are given as the
game gives them (UI_GetOffsetForTextureCoords, UI_CopyRGBToOutputBuffer). JPEGs come from pictures.py. The game reads from
memory only; what is left of reading from a file is run too, by calling load_jpeg_image_swizzle on a jpeg set up for one.
"""
import random
import struct
import subprocess

import build
import pictures
from replay import ARGS, Replay

LIBRARIES = ("stb_image",)
SET, CLEAR, LOAD, LOAD_RAW = 0x14021BF00, 0x14021B540, 0x14021BE60, 0x140219BC0
OFFSET, WRITE = 0x1402DF6B0, 0x1402DF390
POOL = 0x600000
# the exe's globals: the caller's memory and how much of it is used; the last error
MEMORY, REASON = 0x1448CD530, 0x1448CD550


class Machine(Replay):
    def _model(self, name):
        """A FILE here is four numbers in the machine's memory, so that a replay is undone with it: the data's address and
        length, the position, and whether a read found the end."""
        a = [self.mu.reg_read(r) for r in ARGS]
        if name == "fread":  # (to, 1, count, file)
            data, length, at = (self.r64(a[3] + 8 * i) for i in range(3))
            n = min(a[2], length - at)
            self.write(a[0], self.read(data + at, n))
            self.u64(a[3] + 16, at + n)
            if n < a[2]:
                self.u64(a[3] + 24, 1)
            return n
        if name == "fseek":  # (file, by, SEEK_CUR)
            assert a[2] & 3 == 1
            self.u64(a[0] + 16, min(self.r64(a[0] + 8), self.r64(a[0] + 16) + (a[1] & 0x7FFFFFFF)))
            self.u64(a[0] + 24, 0)
            return 0
        if name == "feof":
            return self.r64(a[0] + 24)
        return super()._model(name)

    def _same(self, x, y):
        """Also the same error message, in the exe's and the DLL's data."""
        (a, b), (c, d) = self.images
        return super()._same(x, y) or a <= x < b and c <= y < d and self.cstr(x) == self.cstr(y) != b""


def run(exe, build_id, functions, address):
    library = build.build(*LIBRARIES)
    data = library[3]
    # a static variable, which the DLL's exports don't have
    reason = next(int(line.split()[0], 16) for line in subprocess.run(["x86_64-w64-mingw32-nm", library[0]], check=True, text=True,
                  capture_output=True).stdout.splitlines() if line.endswith(" failure_reason"))
    m = Machine(exe, library, functions, shared=[(data["stbi_mem"], 16, MEMORY), (data["alt_stb_malloc"], 8, 0x1448CD540),
                                                 (data["alt_stb_free"], 8, 0x1448CD548), (reason, 8, REASON)])
    info = address["stbi_jpeg_info_from_memory"][0]
    source, texture, pool, sizes = m.alloc(1 << 17), m.alloc(256 * 256 * 4), m.alloc(POOL), m.alloc(16)
    state, file = m.alloc(0x4000), m.alloc(32)

    def read(jpeg):
        m.write(source, jpeg or b"\0")
        known = m.call(info, source, len(jpeg), sizes, sizes + 4, sizes + 8) & 0xFFFFFFFF
        m.call(SET, pool, POOL)
        got = m.call(LOAD, source, len(jpeg), texture, 256, 256, 3, 2, 4, 1, OFFSET, WRITE)
        m.call(CLEAR)
        return known, got

    def read_file(jpeg):
        """As stbi_jpeg_load_from_file would: start_file, then the reader."""
        m.write(source, jpeg)
        m.write(state, bytes(0x4000))
        m.write(file, struct.pack("<4Q", source, len(jpeg), 0, 0))
        m.u64(state + 0x10, file), m.u32(state + 0x18, 128), m.u32(state + 0x9C, 1)
        m.u64(state + 0xA0, state + 0x9C), m.u64(state + 0xA8, state + 0x9C)
        m.call(SET, pool, POOL)
        got = m.call(LOAD_RAW, state, texture, 256, 256, 3, 2, 4, 1, OFFSET, WRITE)
        m.call(CLEAR)
        return got

    good = []
    for i, options in enumerate(pictures.KINDS):
        w, h = pictures.SIZES[i % len(pictures.SIZES)]
        jpeg = pictures.jpeg(pictures.samples(w, h, options.get("planes", 3), seed=i), **options)
        known, got = read(jpeg)
        readable = not options.get("progressive") and options.get("planes", 3) == 3
        assert bool(got) == readable, (options, known, got)
        if known:
            assert struct.unpack("<3i", m.read(sizes, 12)) == (w, h, options.get("planes", 3)), options
        whole = m.read(texture, 256 * 256 * 4)
        assert bool(read_file(jpeg)) == readable and m.read(texture, 256 * 256 * 4) == whole, options
        good.append(jpeg)
    rnd = random.Random(29)
    for i in range(60):
        read(pictures.damaged(good[i % len(good)], rnd))
    for jpeg in (b"", b"\xFF", b"\xFF\xD8", bytes(300)):
        read(jpeg)
    return m
