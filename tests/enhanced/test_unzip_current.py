"""P0045 (B0050 to B0052): minizip's unzip.c from zlib 1.4 behind the game's zip reader.

Every archive the original lists and reads, one of the game's own among them, the enhanced reader lists and reads the same, by
its functions and through the exe's file system code, which looks into a handle. Archives made to do harm end in an error, with
nothing written outside its block and nothing left open.
"""
import random
import struct
import zipfile
import zlib

from persistent import Machine
from unicorn import UC_HOOK_CODE

import zips  # tests/library, whose path persistent.py adds

BUILDS = ["iw5mp_ship"]
PATCH = "P0045"

FUNCTIONS = ["unz" + n for n in ("Open", "ReOpen", "Close", "GetGlobalInfo", "GetCurrentFileInfo", "GetCurrentFileInfoPosition",
                                 "SetCurrentFileInfoPosition", "GoToFirstFile", "GoToNextFile", "OpenCurrentFile",
                                 "CloseCurrentFile", "ReadCurrentFile", "tell")]
SIZE = 0x48                       # in a handle: the open entry's size
# the file system (docs/external-libraries.md)
LOAD_ZIP, OPEN_READ, READ, SEEK, TELL, LENGTH, CLOSE = (0x140304AF0, 0x1403031B0, 0x1403051A0, 0x1403059B0, 0x140304180, 0x1403067A0,
                                                      0x140303000)
SEARCH_PATHS, COM_ERROR = 0x14891DC60, 0x14026B980
CURRENT, END, SET = 0, 1, 2       # its seek origins


class Guarded(Machine):
    """Every block is followed by bytes that must stay as they are, and must be freed once; freed memory is spoiled."""
    def __init__(self, ctx, enhanced):
        self.live = {}
        super().__init__(ctx)
        self.enhanced = enhanced

    def alloc(self, size, data=b"", fill=0):
        p = super().alloc(size, data, fill)
        self.mu.mem_write(p + size, b"\x5A" * (self.brk - p - size))
        self.live[p] = size
        return p

    def _model(self, name):
        if name == "free":
            p = self.mu.reg_read(zips.ARGS[0])
            return self._free(p) if p else None
        if name == "tolower":
            c = self.mu.reg_read(zips.ARGS[0]) & 0xFFFFFFFF
            return c + 32 if 65 <= c <= 90 else c
        if name == "strncpy":
            to, text, n = (self.mu.reg_read(r) for r in zips.ARGS[:3])
            self.write(to, self.cstr(text)[:n].ljust(n, b"\0"))
            return to
        return super()._model(name)

    def _free(self, p):
        assert p in self.live, f"{p:X} freed but not allocated"
        self.check(p)
        self.mu.mem_write(p, b"\xDD" * self.live.pop(p))

    def check(self, p):
        end = p + self.live[p]
        assert self.read(end, 16 - end % 16) == b"\x5A" * (16 - end % 16), f"written past the end of the block at {p:X}"

    def run(self, name, *args, seconds=20):
        return self.call(self.library("zlib_" + name, self.enhanced), *args, seconds=seconds)

    def finish(self, blocks, brk):
        """Nothing allocated since is left, nothing was overrun; start again from here."""
        for p in self.live:
            self.check(p)
        assert self.live.keys() == blocks, f"{len(self.live) - len(blocks)} blocks left"
        self.brk = brk


def machines(ctx):
    return Guarded(ctx, False), Guarded(ctx, True)


def check_archives(ctx):
    old, new = machines(ctx)
    for name, data in {**zips.archives(), "the game's": zips.small_iwd()}.items():
        lists = []
        for m in (old, new):
            lists.append(zips.reads_as_python(m, m.run, data))
        assert lists[0] == lists[1], name          # the places in the directory too
    assert new.run("unzOpen", new.string(b"missing")) == 0


def check_nothing_left(ctx):
    _, m = machines(ctx)
    path = m.string(zips.PATH)
    m.files[zips.PATH] = zips.archive()
    buffer = m.alloc(100)
    blocks, brk = set(m.live), m.brk
    first = m.run("unzOpen", path)
    second = m.run("unzReOpen", path, first)
    for h in (first, second, first):               # the third time over an open entry
        m.run("unzGoToFirstFile", h)
        assert m.run("unzOpenCurrentFile", h, 1) == 0 and m.run("unzReadCurrentFile", h, buffer, 100) == 100
    assert m.run("unzClose", second) == 0 and m.run("unzClose", first) == 0    # with their entries still open
    m.finish(blocks, brk)


def check_crc(ctx):
    for m in machines(ctx):
        zips.differences_in_crc(m, m.run, True)


def check_null_arguments(ctx):
    for m in machines(ctx):
        for name in FUNCTIONS[2:]:
            assert zips.signed(m.run(name, 0, 0, 0)) == zips.PARAMETER_ERROR, name
        z = zips.Zip(m, m.run, zips.archive())
        for name, args in (("unzReadCurrentFile", (z.buffer, 5)), ("unztell", ()), ("unzCloseCurrentFile", ())):
            assert z.call(name, *args) == zips.PARAMETER_ERROR, name           # no entry open


class FileSystem:
    """The exe's own file system code on one archive, with the zip reader it has or, as the loader does, ours."""
    def __init__(self, ctx, enhanced, data):
        m = self.m = Guarded(ctx, enhanced)
        if enhanced:
            for name in FUNCTIONS:
                m.mu.mem_write(m.library("zlib_" + name, False),
                               b"\xFF\x25\0\0\0\0" + struct.pack("<Q", m.library("zlib_" + name, True)))
        self.errors = []
        m.mu.mem_write(COM_ERROR, b"\xC3")
        m.mu.hook_add(UC_HOOK_CODE, lambda *a: self.errors.append(a[1]), begin=COM_ERROR, end=COM_ERROR)
        m.files[zips.PATH] = data
        self.archive = m.call(LOAD_ZIP, m.string(zips.PATH), m.string(b"iw_00.iwd"))
        self.word, self.buffer = m.alloc(8), m.alloc(1 << 20)
        if self.archive:
            node = m.alloc(0x28)
            m.u64(node + 8, self.archive)
            m.u64(SEARCH_PATHS, node)

    def listing(self):
        """What it kept of the directory: (checksums, {name: place})."""
        m, a = self.m, self.archive
        files, count, table = {}, m.r32(a + 0x314), m.r64(a + 0x328)
        for i in range(count):
            place, name = m.r32(table + 24 * i), m.r64(table + 24 * i + 8)
            files[m.cstr(name)] = place
        return m.r32(a + 0x308), m.r32(a + 0x30C), files

    def open(self, name):
        size = zips.signed(self.m.call(OPEN_READ, self.m.string(name), self.word, 0))
        return self.m.r64(self.word), size

    def read(self, f, size):
        n = zips.signed(self.m.call(READ, self.buffer, size, f))
        return self.m.read(self.buffer, n) if n > 0 else n

    def seek(self, f, offset, origin):
        return zips.signed(self.m.call(SEEK, f, offset, origin)), self.m.call(TELL, f)


def check_file_system(ctx):
    """FS_LoadZipFile, FS_FOpenFileRead, FS_Read, FS_Seek, FS_FTell, FS_FileLength and FS_FCloseFile, unchanged, on both readers."""
    for data in (zips.archive(extras=True), zips.archive(method=zipfile.ZIP_DEFLATED), zips.small_iwd()):
        both = [FileSystem(ctx, enhanced, data) for enhanced in (False, True)]
        assert both[0].listing() == both[1].listing()
        contents = {e[1].lower(): c for e, c in zips.expected(data)}
        assert both[1].listing()[2].keys() == contents.keys()
        rnd = random.Random(7)
        names = [n for n in contents if len(n) < 200]
        for fs in both:
            for name in names:
                f, size = fs.open(name.upper().replace(b"/", b"\\"))
                assert f and size == len(contents[name]) and fs.read(f, 1 << 20) == (contents[name] or 0), name
                fs.m.call(CLOSE, f)
        big = sorted(names, key=lambda n: -len(contents[n]))[:2]
        steps = [(rnd.randrange(2), rnd.choice((CURRENT, END, SET)), rnd.random(), rnd.randrange(1, 3000)) for _ in range(60)]
        for fs in both:
            handles = [(fs.open(n)[0], contents[n]) for n in big]          # at once: the second handle is a new one
            at = [0, 0]
            for which, origin, part, size in steps:
                f, content = handles[which]
                to = int(part * len(content))
                offset = to - (0, len(content), 0)[origin] if origin else to - at[which]
                assert fs.seek(f, offset, origin) == (0, to), (fs.m.enhanced, origin, offset)
                assert fs.read(f, size) == (content[to:to + size] or 0)
                at[which] = min(len(content), to + size)
                assert fs.m.call(LENGTH, f) == len(content)
            for f, _ in handles:
                fs.m.call(CLOSE, f)
            assert not fs.errors and not fs.m.unmodelled


def damaged(place, form, *values, at=None, data=None):
    """An archive with a field of the end record ("end"), the first directory entry or its local header changed."""
    data = bytearray(data or zips.archive(method=zipfile.ZIP_STORED, files={"a.cfg": b"seta x 1\n" * 40, "b.cfg": b"b" * 50}))
    base = {"end": data.rindex(b"PK\5\6"), "directory": data.index(b"PK\1\2"), "local": 0}[place]
    struct.pack_into(form, data, base + at, *values)
    return bytes(data)


def check_long_names(ctx):
    """B0050: a name of 256 bytes or more fills the game's buffer, and the original leaves it without an end."""
    data = zips.archive(files={"n" * 300: b"long", "short": b"short"})
    for m in machines(ctx):
        z = zips.Zip(m, m.run, data)
        m.write(z.name, b"#" * 0x110)
        assert z.call("unzGetCurrentFileInfo", z.info, z.name, 0x100, 0, 0, 0, 0) == 0
        assert m.read(z.name, 0x101) == (b"n" * 255 + b"\0#" if m.enhanced else b"n" * 256 + b"#")
    fs = FileSystem(ctx, True, data)
    assert fs.listing()[2].keys() == {b"n" * 255, b"short"} and fs.open(b"short")[1] == 5


def check_impossible_entries(ctx):
    """B0051: counts, sizes and places the archive has no room for."""
    _, m = machines(ctx)
    for data in (damaged("end", "<HH", 60000, 60000, at=8), damaged("end", "<I", 0xFFFFFFF0, at=16),
                 damaged("end", "<I", 0xFFFFFFFF, at=12), damaged("end", "<HH", 0, 1, at=8)):
        blocks, brk = set(m.live), m.brk
        m.files[zips.PATH] = data
        assert m.run("unzOpen", m.string(zips.PATH)) == 0
        blocks.add(brk + 16)                       # the path
        m.finish(blocks, brk)
    entries = {"directory": [("<I", 24, 0x7FFFFFFF), ("<I", 24, 0xFFFFFFFF), ("<I", 24, 361), ("<I", 20, 0xFFFFFFF0),
                             ("<H", 10, 12), ("<I", 42, 0xFFFFFF00), ("<I", 42, 5)], "local": [("<I", 0, 0), ("<H", 26, 9)]}
    for place, changes in entries.items():
        for form, at, value in changes:
            fs = FileSystem(ctx, True, damaged(place, form, value, at=at))
            f, size = fs.open(b"a.cfg")
            assert size == 0 and fs.read(f, 100) == zips.PARAMETER_ERROR, (place, at)   # empty, not memory for 2 GB
            assert fs.open(b"b.cfg")[1] == 50                                       # the rest of the archive is still there
    old = FileSystem(ctx, False, damaged("directory", "<I", 0x7FFFFFFF, at=24))
    assert old.open(b"a.cfg")[1] == 0x7FFFFFFF


def check_missing_data(ctx):
    """B0052: an entry with less data than its size. The original leaves the rest of the buffer as it was, or never returns."""
    old, new = machines(ctx)
    text = zips.texts()["fileSysCheck.cfg"]
    data = bytearray(zips.archive(files={"a": text}, method=zipfile.ZIP_DEFLATED))
    middle = data.index(b"PK\1\2") // 2
    data[middle:middle + 40] = b"\xFF" * 40
    for m in (old, new):
        z = zips.Zip(m, m.run, bytes(data))
        assert z.open(z.details()[9]) == 0
        m.write(z.buffer, b"#" * (len(text) + 1))
        assert z.call("unzReadCurrentFile", z.buffer, len(text)) < len(text)
        got = m.read(z.buffer, len(text) + 1)
        good = z.call("unztell")
        assert good < len(text) and got[-1:] == b"#"
        assert got[good:-1] == (b"\0" if m.enhanced else b"#") * (len(text) - good)
    # stored, with fewer bytes than its size in the directory and the local header alike: refused; the original reads for ever
    stored = zips.archive(files={"a": b"0123456789"}, method=zipfile.ZIP_STORED)
    stored = damaged("local", "<I", 5000, at=22, data=damaged("directory", "<I", 5000, at=24, data=stored))
    z = zips.Zip(new, new.run, stored)
    assert z.open(z.details()[9]) == zips.BAD_ZIP
    z = zips.Zip(old, old.run, stored)
    assert z.open(z.details()[9]) == 0
    try:
        old.run("unzReadCurrentFile", z.handle, z.buffer, 5000, seconds=2)
        raise AssertionError("the original returned")
    except RuntimeError as e:
        assert "did not return" in str(e)


def check_random_damage(ctx):
    """Bytes changed or cut anywhere: every call returns, inside its memory; what passes the CRC is what the CRC says."""
    rnd, m = random.Random(21), Guarded(ctx, True)
    files = {"a.cfg": b"seta x 1\n" * 60, "images/b.iwi": bytes(rnd.randrange(256) for _ in range(300)), "c": b"c" * 5000}
    whole = zips.archive(files=files, extras=True, comment=b"end")
    directory = whole.index(b"PK\1\2")
    z = zips.Zip(m, m.run, whole)
    z.call("unzClose")
    blocks, brk = set(m.live), m.brk
    opened = read = 0
    for i in range(500):
        data = bytearray(whole)
        for _ in range(rnd.randrange(1, 4)):
            at = rnd.randrange(directory, len(data)) if i % 3 else rnd.randrange(len(data))
            data[at] = rnd.choice((0, 0xFF, 0x7F, 0x80, rnd.randrange(256)))
        if i % 10 == 0:
            del data[rnd.randrange(len(data)):]
        m.files[zips.PATH] = bytes(data)
        z.handle = m.run("unzOpen", z.path)
        if z.handle:
            opened += 1
            z.call("unzGetGlobalInfo", z.word)
            count = m.r32(z.word)
            assert count <= len(data) // 46
            places = []
            for _ in range(count):
                entry = z.details()
                if entry[0]:
                    break
                places.append((entry[9], entry[3]))
                z.call("unzGoToNextFile")
            for place, crc in places:
                result = z.open(place)
                size = m.r32(z.handle + SIZE)
                assert size == 0 if result else size <= len(data) * 1032
                if result == 0 and size <= 1 << 20:
                    content = z.all(1 << 20) or b""
                    closed = z.call("unzCloseCurrentFile")
                    if isinstance(content, bytes) and len(content) == size and closed == 0:
                        assert zlib.crc32(content) == crc
                        read += 1
            assert z.call("unzClose") == 0
        m.finish(blocks, brk)
    assert opened > 100 and read > 200, (opened, read)  # damage that leaves most of an archive whole, too


CHECKS = [check_archives, check_nothing_left, check_crc, check_null_arguments, check_file_system, check_long_names,
          check_impossible_entries, check_missing_data, check_random_damage]
