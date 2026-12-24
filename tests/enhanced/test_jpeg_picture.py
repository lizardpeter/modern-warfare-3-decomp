"""P0044 (B0047 to B0049): downloaded JPEG pictures are read by libjpeg-turbo 3.2.2 instead of the game's stb_image 1.29.

- every way of storing color, odd sizes, restart markers: the same texture as the original's within rounding, and close to the
  picture before compression; no slant at any width, in either;
- progressive and gray pictures, which the original refuses, are shown;
- pictures with a few hundred kinds of damage, cut short, too large, or asking for thousands of passes: refused without a
  texel written, or whole; never a byte outside the texture or a block of memory left behind or overrun;
- a color table with too many codes, which overwrites the original's return address (B0047), is refused;
- a file that stops after a marker, on which the original never returns (B0049), is refused;
- a picture wider than the texture's shape, which the original writes 4 GB away (B0048), shows its middle;
- what the game's own encoder writes (screenshots, videos) is read back;
- the game's own callers, with the loader's jumps in place, show the picture where the original does.
"""
import random
import struct
import sys

import numpy as np
from unicorn import x86_const as X

from harness import symbols
from persistent import ARGS, Machine

sys.path.insert(0, str(symbols.ROOT / "tests" / "library"))
import pictures  # noqa: E402
from replay import Fault  # noqa: E402

BUILDS = ["iw5mp_ship"]
PATCH = "P0044"

SET, CLEAR = 0x14021BF00, 0x14021B540
OFFSET, WRITE = 0x1402DF6B0, 0x1402DF390  # UI_GetOffsetForTextureCoords, UI_CopyRGBToOutputBuffer
POOL, GUARD = 0x600000, b"\x5A" * 0x4000
KEPT = [getattr(X, f"UC_X86_REG_{n}") for n in ("RBX", "RBP", "RSI", "RDI", "R12", "R13", "R14", "R15",
                                                *(f"XMM{i}" for i in range(6, 16)))]
RSP = X.UC_X86_REG_RSP


class Reader(Machine):
    def __init__(self, ctx, enhanced, width=160, height=96):
        super().__init__(ctx)
        name = "stbi_jpeg_load_from_memory_swizzle"
        self.enhanced, self.live, self.jumps = enhanced, {}, {}
        self.info = self.library("stb_image_stbi_jpeg_info_from_memory", enhanced)
        self.load = ctx.recon.exports[name] if enhanced else symbols.resolve(ctx.build, name)[0]
        assert self.info and self.load
        self.width, self.height, self.size = width, height, width * height * 4
        self.source, self.pool, self.numbers = self.alloc(1 << 20), self.alloc(POOL), self.alloc(16)
        self.texture = self.alloc(self.size + 2 * len(GUARD)) + len(GUARD)
        self.start = self.brk

    def _model(self, name):
        a = [self.mu.reg_read(r) for r in ARGS]
        if name == "malloc":
            p = self.alloc(a[0] + 32, fill=0xA5)  # what malloc gives isn't zero
            self.write(p + a[0], b"\xEE" * 32)
            self.live[p] = a[0]
            return p
        if name == "free":
            if a[0]:
                assert self.read(a[0] + self.live.pop(a[0]), 32) == b"\xEE" * 32, "wrote past the end of a block"
            return 0
        if name == "__intrinsic_setjmp":
            assert a[1] == 0  # no frame: longjmp must not unwind
            sp = self.mu.reg_read(RSP)
            self.jumps[a[0]] = sp, self.r64(sp), [self.mu.reg_read(r) for r in KEPT]
            return 0
        if name == "longjmp":
            sp, back, kept = self.jumps[a[0]]
            assert sp > self.mu.reg_read(RSP), "the function that called setjmp has returned"
            for r, v in zip(KEPT, kept):
                self.mu.reg_write(r, v)
            self.u64(sp, back)
            self.mu.reg_write(RSP, sp)
            return a[1] & 0xFFFFFFFF or 1
        return super()._model(name)

    def clear(self):
        self.brk, self.live, self.jumps = self.start, {}, {}
        self.write(self.texture - len(GUARD), GUARD + bytes(self.size) + GUARD)

    def texels(self):
        """The texture as height x width x (blue, green, red, alpha)."""
        assert self.read(self.texture - len(GUARD), len(GUARD)) == GUARD, "wrote before the texture"
        assert self.read(self.texture + self.size, len(GUARD)) == GUARD, "wrote after the texture"
        return np.frombuffer(self.read(self.texture, self.size), np.uint8).reshape(self.height, self.width, 4)

    def measure(self, data, length=None):
        self.clear()
        self.write(self.source, data or b"\0")
        self.write(self.numbers, b"\xFF" * 12)
        n = len(data) if length is None else length
        known = self.call(self.info, self.source, n, self.numbers, self.numbers + 4, self.numbers + 8) & 0xFFFFFFFF
        assert not self.live, "memory kept"
        got = struct.unpack("<3i", self.read(self.numbers, 12))
        assert known == 1 or known == 0 and got == (-1, -1, -1)
        return got if known else None

    def picture(self, data, left=0, top=0, length=None, depth=4):
        """The texture, or None for a refused picture."""
        self.clear()
        self.write(self.source, data or b"\0")
        self.call(SET, self.pool, POOL)
        got = self.call(self.load, self.source, len(data) if length is None else length, self.texture, self.width, self.height,
                        left, top, depth, 1, OFFSET, WRITE)
        self.call(CLEAR)
        assert got in (0, self.texture), hex(got)
        assert not self.live, "memory kept"
        texels = self.texels()
        if not got:
            assert not self.enhanced or not texels.any(), "part of a refused picture was written"
            return None
        return texels


def bgr(samples):
    """Brightness and color samples (or gray ones) as blue, green, red, alpha."""
    y, cb, cr = (samples[:, :, i].astype(float) for i in (0, 1, 2)) if samples.shape[2] == 3 else (samples[:, :, 0],) + (128.0,) * 2
    out = np.stack([y + 1.772 * (cb - 128), y - 0.344136 * (cb - 128) - 0.714136 * (cr - 128), y + 1.402 * (cr - 128)], 2)
    return np.concatenate([out.clip(0, 255), np.full((*y.shape, 1), 255.0)], 2)


def apart(a, b):
    d = np.abs(a.astype(float) - b.astype(float))
    return d.mean(), d.max()


def check_pictures(ctx):
    old, new = Reader(ctx, False), Reader(ctx, True)
    for i in range(40):
        options = pictures.KINDS[i % len(pictures.KINDS)]
        w, h = pictures.SIZES[(i + i // len(pictures.KINDS)) % len(pictures.SIZES)]
        planes = options.get("planes", 3)
        samples = pictures.samples(w, h, planes, seed=i)
        data = pictures.jpeg(samples, **options)
        what = w, h, options
        if planes == 4:
            assert old.picture(data) is None and new.picture(data) is None and new.measure(data) is None, what
            continue
        assert new.measure(data) == (w, h, planes), what
        assert old.measure(data) == (None if options.get("progressive") else (w, h, planes)), what
        a, b = old.picture(data, 7, 9), new.picture(data, 7, 9)
        rest = b.copy()
        rest[9:9 + h, 7:7 + w] = 0
        assert not rest.any(), what
        b = b[9:9 + h, 7:7 + w]
        if planes == 1 or options.get("progressive"):
            assert a is None, what
        else:
            # the original mixes the last two samples of a line the wrong way round when only the width of color is halved
            # (resample_row_h_2, put right in later versions of stb_image)
            until = w - 2 if (options.get("across", 2), options.get("down", 2)) == (2, 1) else w
            mean, most = apart(a[9:9 + h, 7:7 + until], b[:, :until])
            assert mean < 1 and most <= 6, (what, mean, most)
        if options.get("quality", 90) >= 90 and w > 8:
            for texels in (b, a[9:9 + h, 7:7 + w]) if a is not None else (b,):  # a slanted picture would be far off
                mean, most = apart(texels, bgr(samples))
                assert mean < (7 if options.get("across") == 4 else 3), (what, mean, most)


def check_progressive_is_the_same_picture(ctx):
    new = Reader(ctx, True)
    for w, h in pictures.SIZES[:5]:
        samples = pictures.samples(w, h, kind="noise")
        for down in (1, 2):
            a, b = (new.picture(pictures.jpeg(samples, 2, down, 80, progressive)) for progressive in (0, 1))
            assert np.array_equal(a, b), (w, h, down)


def check_damaged_pictures(ctx):
    old, new, rnd = Reader(ctx, False), Reader(ctx, True), random.Random(44)
    good = [pictures.jpeg(pictures.samples(w, h, seed=w), 2, down, 80, progressive, restart)
            for w, h, down, progressive, restart in ((64, 48, 2, 0, 0), (50, 33, 1, 0, 4), (64, 48, 2, 1, 0), (31, 40, 2, 1, 2))]
    refused = both = only_old = only_new = 0
    for i in range(400):
        data = pictures.damaged(good[i % 4], rnd)
        size, b = new.measure(data), new.picture(data)
        assert b is None or size is not None, i
        refused += b is None
        if i % 4 < 2:  # those the original could read
            a = old.picture(data)
            both += a is not None and b is not None
            only_old += a is not None and b is None
            only_new += a is None and b is not None
    # Where they disagree: the original decodes with a table the file never gave, or one no decoder should take; and it gives
    # up on stray bytes after a damaged pass, which libjpeg-turbo steps over
    assert 200 < refused < 380 and both > 20 and only_old < 15 and only_new < 25, (refused, both, only_old, only_new)


def check_cut_pictures(ctx):
    """A picture whose end is missing is refused by both, wherever it is cut."""
    old, new = Reader(ctx, False), Reader(ctx, True)
    for progressive in (0, 1):
        data = pictures.jpeg(pictures.samples(40, 40), progressive=progressive)
        for n in [*range(0, 24), *range(24, len(data), 41), len(data) - 2, len(data) - 1]:
            assert new.picture(data[:n]) is None, (progressive, n)
            assert progressive or n == 4 or old.picture(data[:n]) is None, n
        assert new.picture(data) is not None


def check_marker_without_its_length(ctx):
    """B0049: a file that stops right after a marker it should skip. The original takes the missing length for 0, goes back the
    two bytes of it, and reads the marker again, for ever."""
    for marker in (b"\xFF\xE0", b"\xFF\xEF", b"\xFF\xFE"):
        old, new = Reader(ctx, False), Reader(ctx, True)
        assert new.picture(b"\xFF\xD8" + marker) is None and new.measure(b"\xFF\xD8" + marker) is None
        old.write(old.source, b"\xFF\xD8" + marker)
        try:
            old.call(old.info, old.source, 4, old.numbers, old.numbers + 4, old.numbers + 8, seconds=3)
        except RuntimeError:
            assert old.info <= old.mu.reg_read(X.UC_X86_REG_RIP) < old.info + 2299  # still in the same call
        else:
            raise AssertionError("the original returned after all")


def check_impossible_pictures(ctx):
    new = Reader(ctx, True)
    data = pictures.jpeg(pictures.samples(64, 48))
    at = data.index(b"\xFF\xC0")
    for w, h in ((65500, 65500), (65535, 1), (161, 48), (64, 97), (0, 48), (64, 0)):
        assert new.picture(data[:at + 5] + struct.pack(">HH", h, w) + data[at + 9:]) is None, (w, h)
    for samples in (0x00, 0x50, 0x15, 0xFF):
        assert new.picture(data[:at + 11] + bytes([samples]) + data[at + 12:]) is None, hex(samples)
    exact = pictures.jpeg(pictures.samples(160, 96))
    assert new.picture(exact) is not None
    scans = pictures.jpeg(pictures.samples(64, 48), progressive=1)
    last = scans.rindex(b"\xFF\xDA")  # its last pass over the picture, 3000 more times
    assert new.picture(scans[:-2] + scans[last:-2] * 3000 + b"\xFF\xD9") is None
    for length in (0, -1, -(1 << 31)):
        assert new.picture(data, length=length) is None and new.measure(data, length=length) is None
    assert new.picture(data, depth=3) is None
    assert new.call(new.info, new.source, 0, 0, 0, 0) & 0xFFFFFFFF == 0
    new.write(new.source, data)
    assert new.call(new.info, new.source, len(data), 0, 0, 0) & 0xFFFFFFFF == 1


def check_table_with_too_many_codes(ctx):
    """B0047: 255 codes of each length from 9 to 16, where a table holds 256 in all."""
    data = pictures.jpeg(pictures.samples(64, 48))
    counts = bytes([0] * 8 + [255] * 8)
    table = b"\xFF\xC4" + struct.pack(">H", 2 + 17 + 2040) + b"\x13" + counts + b"\x41" * 2040
    hostile = data[:2] + table + data[2:]
    for call in ("measure", "picture"):
        try:
            getattr(Reader(ctx, False), call)(hostile)
        except Fault:
            pass
        else:
            raise AssertionError("the original read it after all")
        assert getattr(Reader(ctx, True), call)(hostile) is None
    old = Reader(ctx, False)
    try:
        old.picture(hostile)
    except Fault:
        # the ret at the end of stbi_jpeg_load_from_memory_swizzle, with bytes of the file where the way back was
        assert old.mu.reg_read(X.UC_X86_REG_RIP) in (0x4141414141414141, 0x14021BEFC), hex(old.mu.reg_read(X.UC_X86_REG_RIP))
        assert old.r64(old.mu.reg_read(RSP) - (8 if old.mu.reg_read(X.UC_X86_REG_RIP) != 0x14021BEFC else 0)) == 0x4141414141414141


def check_outside_the_texture(ctx):
    """B0048: the viewer's left edge is negative for a picture that is wider than the texture's shape."""
    new, samples = Reader(ctx, True), pictures.samples(150, 40)
    data = pictures.jpeg(samples, 1, 1, 95)
    whole = new.picture(data)[:40, :150]
    try:
        Reader(ctx, False).picture(data, -42)
    except Fault:
        pass
    else:
        raise AssertionError("the original wrote inside the texture after all")
    for left, top in ((-42, 0), (-150, 0), (30, 0), (0, -9), (0, 80), (-2 ** 31, 0), (2 ** 31 - 1, 2 ** 31 - 1), (160, 96)):
        want = np.zeros((96, 160, 4), np.uint8)
        for y in range(40):
            for x in range(150):
                if 0 <= x + left < 160 and 0 <= y + top < 96:
                    want[y + top, x + left] = whole[y, x]
        assert np.array_equal(new.picture(data, left, top), want), (left, top)


def check_own_encoder(ctx):
    """jpeg_encode::encode (screenshots and videos): what the game writes, both read back as the picture."""
    encode = 0x140215420
    old, new = Reader(ctx, False), Reader(ctx, True)
    w, h = 96, 64
    y, x = np.mgrid[0:h, 0:w]
    planes = [(128 + 90 * np.sin((x + 2 * y) / 19)).astype(np.uint8), (128 + 50 * np.sin(x[::2, ::2] / 17)).astype(np.uint8),
              (128 + 50 * np.cos(y[::2, ::2] / 13)).astype(np.uint8)]
    for quality in (64, 256):
        m = Reader(ctx, False)
        m.clear()
        this, out = m.alloc(0x400), m.alloc(1 << 17)
        at = [m.alloc(p.size, p.tobytes()) for p in planes]
        end = m.call(encode, this, out, w, h, w, quality, *at, 1, 0)  # 1: with its tables, as a screenshot
        data = m.read(out, end - out)
        assert data[:2] == b"\xFF\xD8" and data[-2:] == b"\xFF\xD9" and len(data) > 1000
        assert old.measure(data) == new.measure(data) == (w, h, 3)
        a, b = old.picture(data)[:h, :w], new.picture(data)[:h, :w]
        assert apart(a, b)[0] < 1 and apart(a, b)[1] <= 6, apart(a, b)
        samples = np.stack([planes[0], *(p.repeat(2, 0).repeat(2, 1) for p in planes[1:])], 2)
        assert apart(b, bgr(samples))[0] < 4, (quality, apart(b, bgr(samples)))


def check_in_the_game(ctx):
    """The game's callers: the message of the day's picture (1402DF6C0) and the screenshot viewer (UI_ScreenshotUpdate)."""
    motd, viewer = 0x1402DF6C0, 0x1402E02F0
    seen = {}
    for enhanced in (False, True):
        m = Reader(ctx, enhanced)
        if enhanced:  # the loader's 14-byte jumps
            for name, to in (("lib_stb_image_stbi_jpeg_info_from_memory", m.info), ("stbi_jpeg_load_from_memory_swizzle", m.load)):
                m.write(symbols.resolve(ctx.build, name)[0], b"\xFF\x25\0\0\0\0" + struct.pack("<Q", to))
        image, texture, table, code = m.alloc(0x40), m.alloc(8), m.alloc(0x200), m.alloc(0x80)
        # LockRect(this, level, rect, ...) and UnlockRect
        m.write(code, b"\x41\xC7\x00" + struct.pack("<I", m.width * 4) + b"\x48\xB8" + struct.pack("<Q", m.texture)
                + b"\x49\x89\x40\x08\x31\xC0\xC3")
        m.write(code + 0x40, b"\x31\xC0\xC3")
        m.u64(image, texture), m.u64(texture, table), m.u64(table + 0x98, code), m.u64(table + 0xA0, code + 0x40)
        m.write(image + 0x18, struct.pack("<HH", m.width, m.height))
        m.write(0x1401DB380, b"\x48\xB8" + struct.pack("<Q", image) + b"\xC3")       # Image_Register
        m.write(0x1402891F0, b"\xB0\x01\xC3")                                        # Sys_IsMainThread
        for va in (0x1401F4870, 0x1401F4960, 0x1402E0530):                           # the renderer's lock, the thumbnails
            m.write(va, b"\xC3")
        m.u32(0x140E1EBEC, 0)                                                        # not connected
        m.u64(0x14884DE10, m.pool)                                                   # g_jpegDecompressionBuffer
        m.start = m.brk
        for w, h in ((64, 48), (50, 33), (160, 96), (33, 95), (150, 40)):
            data = pictures.jpeg(pictures.samples(w, h), 2, 2, 90)
            m.clear()
            m.write(m.source, data)
            assert m.call(motd, 0, m.source, len(data)) & 0xFF == 1, (w, h)
            texels = m.texels()
            top, left = (m.height - h) // 2, (m.width - w) // 2
            assert (texels[:, :, 3] == 255).sum() == w * h and texels[top:top + h, left:left + w, 3].all(), (w, h)
            seen["motd", w, h, enhanced] = texels

            m.clear()
            m.write(m.source, data)
            m.u32(0x14884E090, 2), m.u64(0x14884E0B0, m.source), m.u32(0x14884E0A0, len(data))
            wide = w * m.height > h * m.width
            try:
                m.call(viewer, 0)
            except Fault:
                assert wide and not enhanced, (w, h)
                break
            assert m.r32(0x14884E090) == 3 and not (wide and not enhanced), (w, h)
            texels = m.texels()
            left = int((int(h * m.width / m.height) - w) / 2)  # UI_GetLetterBoxBiasX
            assert (texels[:, :, 3] == 255).sum() == h * (w + min(left, 0)), (w, h, left)
            seen["viewer", w, h, enhanced] = texels
            assert not m.live
    pairs = [k[:3] for k in seen if not k[3]]
    assert len(pairs) == 9
    for k in pairs:
        mean, most = apart(seen[*k, False], seen[*k, True])
        assert mean < 1 and most <= 6, (k, mean, most)


CHECKS = [check_pictures, check_progressive_is_the_same_picture, check_damaged_pictures, check_cut_pictures,
          check_impossible_pictures, check_table_with_too_many_codes, check_marker_without_its_length,
          check_outside_the_texture, check_own_encoder, check_in_the_game]
