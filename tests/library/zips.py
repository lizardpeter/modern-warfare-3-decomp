"""unzip.c 0.15 (minizip) in the Store exes: whole archives listed and read through the exe's own functions, each compared with
Python's zipfile here and with the source by replay.py.

The game changed its copy; the replays leave out only what the source has no answer for:

- it reads into nothing (a null buffer) to move ahead, where the source would write to it;
- multiplayer looks at an entry's CRC only when the opener asks; single player never does, and its reading state has no room for
  one, so there the functions that use that state are not the source's any more (REWRITTEN).

Two more changes show only on damaged archives, and are checked on their own (`differences`): a short read is not noticed, and
the directory's 16-bit fields are taken as signed.
"""
import io
import struct
import zipfile
from pathlib import Path

from replay import ARGS

ROOT = Path(__file__).resolve().parents[2]
INFO, HANDLE = 0x50, 0x88
READING = 0x80                      # the handle's pointer to the reading state
CRC_WANTED = 0x70                   # in it, multiplayer's: 0 when the opener didn't ask
REWRITTEN = ("unzOpenCurrentFile", "unzReadCurrentFile", "unzCloseCurrentFile")   # single player's
PARAMETER_ERROR, END_OF_LIST, BAD_ZIP, BAD_CRC = -102, -100, -103, -105
PATH = b"C:\\iw5\\main\\iw_00.iwd"


class Stream(io.RawIOBase):
    """A file zipfile can't seek in: it then writes sizes and CRCs after the data (flag 8)."""
    def __init__(self):
        self.data = bytearray()

    def writable(self):
        return True

    def write(self, b):
        self.data += b
        return len(b)


def texts():
    return {"images/~a_col-rgb&b_spc.iwi": bytes(range(256)) * 90, "mp/empty.txt": b"", "x": b"x",
            "sound/music/" + "long" * 50 + ".mp3": b"".join(b"%d " % (i * i) for i in range(9000)),
            "fileSysCheck.cfg": b"0123456789" * 3277}


def archive(before=b"", comment=b"", streamed=False, extras=False, files=None, method=None):
    out = Stream() if streamed else io.BytesIO()
    if not streamed:
        out.write(before)
    with zipfile.ZipFile(out, "w") as z:
        for i, (name, data) in enumerate((files or texts()).items()):
            entry = zipfile.ZipInfo(name, (2011, 11, 8, 13, 5, 2 * i))
            entry.compress_type = method if method is not None else (zipfile.ZIP_DEFLATED, zipfile.ZIP_STORED)[i % 2]
            if extras:
                entry.extra = struct.pack("<HHI", 0x4141, 4 + i, i) + b"e" * i
                entry.comment = b"comment %d" % i
            z.writestr(entry, data)
        z.comment = comment
    return bytes(out.data) if streamed else out.getvalue()


def archives():
    return {"plain": archive(), "comments": archive(comment=b"PK" * 700, extras=True), "in a file": archive(before=b"MZ" * 900),
            "streamed": archive(streamed=True)}


def small_iwd():
    """The smallest of the game's own archives (178 KB), from an install folder or URL as tests/assets takes it."""
    import os
    import sys
    sys.path.insert(0, str(ROOT / "tools"))
    import trim_install
    name, kept = "localized_english_iw00.iwd", ROOT / "build" / "library" / "localized_english_iw00.iwd"
    if not kept.is_file():
        source = trim_install.Source(os.environ.get("IW5_INSTALL", "https://r2.houseofkublai.com/mw3/DUMP"))
        kept.parent.mkdir(parents=True, exist_ok=True)
        kept.write_bytes(source.read(f"main/{name}", 0, source.size(f"main/{name}") - 1))
    return kept.read_bytes()


def signed(v):
    return struct.unpack("<i", struct.pack("<I", v & 0xFFFFFFFF))[0]


class Zip:
    """An archive open through a build's functions. call(name, *arguments) runs one."""
    def __init__(self, m, call, data, path=PATH):
        self.m, self.raw = m, call
        m.files[path] = data
        self.path, self.info, self.name = m.string(path), m.alloc(INFO), m.alloc(0x110)
        self.comment, self.extra, self.word, self.buffer = m.alloc(0x100), m.alloc(0x100), m.alloc(16), m.alloc(1 << 20)
        self.handle = call("unzOpen", self.path)

    def call(self, name, *args):
        return signed(self.raw(name, self.handle, *args))

    def details(self):
        """The current entry: (result, name, method, crc, sizes, date, extra field, comment, place in the directory)."""
        m = self.m
        r = self.call("unzGetCurrentFileInfo", self.info, self.name, 0x100, self.extra, 0x100, self.comment, 0x100)
        if r:
            return (r,)
        v = struct.unpack("<20I", m.read(self.info, INFO))
        assert self.call("unzGetCurrentFileInfoPosition", self.word) == 0
        return (0, m.cstr(self.name), v[3], v[5], v[6], v[7], (v[19], v[18] + 1, v[17], v[16], v[15], v[14]),
                m.read(self.extra, v[9]) if v[9] else b"", m.cstr(self.comment), m.r32(self.word))

    def listing(self):
        assert self.call("unzGetGlobalInfo", self.word) == 0
        count, out = self.m.r32(self.word), []
        assert self.call("unzGoToFirstFile") == 0
        for i in range(count):
            out.append(self.details())
            assert out[-1][0] == 0
            assert self.call("unzGoToNextFile") == (END_OF_LIST if i + 1 == count else 0)
        return out

    def open(self, position, check=1):
        assert self.call("unzSetCurrentFileInfoPosition", position) == 0
        return self.call("unzOpenCurrentFile", check)

    def read(self, size):
        n = self.call("unzReadCurrentFile", self.buffer, size)
        return self.m.read(self.buffer, n) if n > 0 else n

    def all(self, piece):
        out = b""
        while True:
            assert self.call("unztell") == len(out)
            data = self.read(piece)
            if not isinstance(data, bytes):
                return out if data == 0 else data
            out += data


def expected(data):
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        return [((0, i.filename.encode("latin1"), i.compress_type, i.CRC, i.compress_size, i.file_size, i.date_time, i.extra, i.comment),
                 z.read(i)) for i in z.infolist()]


def reads_as_python(m, call, data, pieces=(1 << 20, 4001)):
    """An archive lists and reads as zipfile has it: whole, in pieces, part of a file, a file again, and two files at once."""
    z, want = Zip(m, call, data), expected(data)
    listed = z.listing()
    assert [e[:9] for e in listed] == [e for e, _ in want]
    places = [e[9] for e in listed]
    for i, (place, (_, content)) in enumerate(zip(places, want)):
        assert z.open(place) == 0
        assert z.all(pieces[i % len(pieces)]) == content, listed[i]
        assert z.call("unzCloseCurrentFile") == 0
    big = max(range(len(want)), key=lambda i: len(want[i][1]))
    content = want[big][1]
    assert z.open(places[big]) == 0 and z.read(1000) == content[:1000]
    other = Zip.__new__(Zip)
    other.__dict__.update(z.__dict__, handle=call("unzReOpen", z.path, z.handle), buffer=m.alloc(1 << 20))
    assert other.handle not in (0, z.handle)
    assert other.open(places[0]) == 0 and other.read(700) == want[0][1][:700]
    assert z.read(5000) == content[1000:6000]          # neither moved the other
    assert other.call("unzReadCurrentFile", 0, 300) == min(300, max(0, len(want[0][1]) - 700))  # ahead, into nothing
    assert z.call("unzReadCurrentFile", 0, 10000) == min(10000, len(content) - 6000)
    assert z.read(100) == (content[16000:16100] or 0) and z.call("unztell") == min(16100, len(content))
    assert z.open(places[big], 0) == 0 and z.read(50) == content[:50]                     # opening again starts again
    assert other.call("unzClose") == 0 and z.call("unzClose") == 0
    return listed


def differences(m, call, multiplayer):
    """What the game's copy does and the source doesn't."""
    data = bytearray(archive())
    end = data.rindex(b"PK\5\6")
    data[end + 8:end + 12] = struct.pack("<HH", 0x8001, 0x8001)
    z = Zip(m, call, bytes(data))
    z.call("unzGetGlobalInfo", z.word)
    assert m.r32(z.word) == 0xFFFF8001                 # 16 bits, as signed
    place = struct.unpack_from("<I", data, end + 16)[0]
    m.files[PATH] = bytes(data[:place + 30])           # the directory's first entry cut short
    m.write(z.info, b"\xEE" * INFO)
    assert z.call("unzGoToFirstFile") == 0             # not noticed
    assert z.call("unzClose") == 0
    differences_in_crc(m, call, multiplayer)


def differences_in_crc(m, call, multiplayer):
    """An entry's CRC is looked at when it is closed, if the opener asked; never in single player."""
    data = bytearray(archive(method=zipfile.ZIP_STORED))
    data[data.index(b"9012345678")] ^= 1               # a byte of the last file
    z = Zip(m, call, bytes(data))
    place = z.listing()[-1][9]
    for check in (1, 0):
        assert z.open(place, check) == 0 and len(z.all(1 << 20)) == 32770
        assert z.call("unzCloseCurrentFile") == (BAD_CRC if check and multiplayer else 0)
    assert z.call("unzClose") == 0


def run(m, address):
    """tests/library's part: the exe's functions (address: {name: [address]}), replayed against the source as they run."""
    at = {n: v[0] for n, v in address.items() if n.startswith("unz")}
    call = lambda name, *args: m.call(at[name], *args)  # noqa: E731
    multiplayer = "crc32" in address
    argument = lambda m, i: m.mu.reg_read(ARGS[i])  # noqa: E731
    if multiplayer:
        def ahead_or_unchecked(m):
            state = m.r64(argument(m, 0) + READING) if argument(m, 0) else 0
            return state and (not argument(m, 1) or not m.r32(state + CRC_WANTED))
        m.changed = {at["unzReadCurrentFile"]: ahead_or_unchecked,
                     at["unzOpenCurrentFile"]: lambda m: not argument(m, 1) & 0xFFFFFFFF}
    else:
        m.changed = {at[name]: lambda m: True for name in REWRITTEN}
    for name, data in archives().items():
        reads_as_python(m, call, data)
    reads_as_python(m, call, small_iwd())
    for name in ("unzClose", "unzCloseCurrentFile", "unztell", "unzGoToFirstFile", "unzGoToNextFile", "unzReadCurrentFile"):
        assert signed(call(name, 0, 0, 0)) == PARAMETER_ERROR
    for data in (b"", b"PK\5\6", b"not a zip" * 500, archive()[:-30]):
        assert Zip(m, call, data).handle == 0
    assert call("unzOpen", m.string(b"missing")) == 0
    damaged = bytearray(archive())                       # a local header that isn't there
    damaged[0] ^= 1
    z = Zip(m, call, bytes(damaged))
    assert z.open(z.listing()[0][9]) == BAD_ZIP and z.call("unzReadCurrentFile", z.buffer, 5) == PARAMETER_ERROR
    m.changed = {va: lambda m: True for va in at.values()}  # from here only the game's own changes
    differences(m, call, multiplayer)
