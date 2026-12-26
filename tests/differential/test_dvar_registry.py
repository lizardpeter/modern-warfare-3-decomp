"""Dvar registry. Seed the Store's globals, including bucket collisions and aliases.
The lock contenders release on the first sleep. No real host threads are used.
"""
import struct

from harness import OBJECTS, TLS_BLOCK, _crt_args

COUNT, SORTED = 0x148956328, 0x148956330
POOL, HASH = 0x14895E330, 0x1489BE330
READY, ACTIVE, AUTOEXEC = 0x1489C0330, 0x1489C0331, 0x1489C0332
SORTING, READERS, WRITERS = 0x1489C033C, 0x1489C0340, 0x1489C0344
PRIORITY = WRITERS + 4
MODIFIED = TLS_BLOCK + 0x28
CALLBACK = 0x1403130D0  # Dvar_ClearModified's entry reused only as a hooked callback
FILE = OBJECTS + 0x100
USER = OBJECTS + 0x200


def case(name, inputs, *, ret="void", fakes=None, observe=None):
    return {"name": "Dvar_" + name, "ret": ret, "inputs": inputs, "builds": ["iw5mp_ship"],
            "fakes": {"Sys_Sleep": release, **(fakes or {})}, "observe": {"Sys_Sleep": "i", **(observe or {})}}


def release(mu):
    # Allow one iteration of the Store's wait paths. These fields are always
    # initialized by the writer, so the runner restores them between calls.
    if _crt_args(mu, 1)[0] == 1:
        mu.mem_write(SORTING, bytes(4))
    elif any(mu.mem_read(WRITERS, 4)):
        mu.mem_write(WRITERS, bytes(4))
    else:
        mu.mem_write(READERS, bytes(4))
    return 0


def registry(n=0, ready=False, sorting=0, readers=0, writers=0, entries=()):
    def setup(w):
        w.u32(COUNT, n)
        w.u8(READY, ready)
        w.u8(ACTIVE, 1)
        w.u32(SORTING, sorting)
        w.u32(READERS, readers)
        w.u32(WRITERS, writers)
        w.u32(MODIFIED, 0x318000FF)
        w.u32(MODIFIED + 4, 0xA0)
        for i in range(n):
            addr = POOL + 96 * i
            w.ptr(SORTED + 8 * i, POOL + 96 * (n - i - 1))
            w.ptr(addr, w.cstr("test_" + str(i)))
            w.u32(addr + 8, (1, 0x10, 0x100, 0xFFFFFFFF, 0)[i % 5])
            w.u8(addr + 12, 4)
            w.write(addr + 48, bytes(range(i + 1, i + 17)))
        for bucket, names in entries:
            head = 0
            for name in reversed(names):
                entry = w.alloc(bytes(96))
                w.ptr(entry, w.cstr(name))
                w.ptr(entry + 0x58, head)
                head = entry
            w.ptr(HASH + bucket * 8, head)
    return setup


def lookup(name, chain, wait):
    bucket = sum((119 + i) * (b - 256 if b > 127 else b) for i, b in enumerate(name.lower())) & 1023
    return {"args": [name + b"\0"], "setup": registry(writers=wait, entries=[(bucket, chain)])}


def shutdown(pointers, readers=0, writers=0):
    def setup(w):
        registry(3, readers=readers, writers=writers)(w)
        w.u8(POOL + 12, 7)
        w.u32(POOL + 8, 0x100)
        strings = (0, w.cstr("one"), w.cstr("two"), w.cstr("three"))
        for i, p in enumerate(pointers):
            w.ptr(POOL + 16 * (i + 1), strings[p])
        for bucket in (0, 77, 1023):
            w.ptr(HASH + 8 * bucket, POOL)
    return {"args": [], "setup": setup}


def begin_priority(mu):
    mu.mem_write(_crt_args(mu, 1)[0], struct.pack("<Qi4s", 0x123456789, -1, b"last"))
    return 0


def save_setup(w):
    registry(3, writers=1)(w)
    for i, size in enumerate((0, 1023, 1100)):
        entry = POOL + 96 * i
        w.ptr(entry, w.cstr(b"N" * size))
        w.ptr(entry + 16, w.cstr(b"v" * (1100 - size)))
        w.ptr(entry + 88, entry + 96 if i == 0 else 0)
    w.ptr(HASH, POOL)
    w.ptr(HASH + 1023 * 8, POOL + 192)


def format_value(mu):
    value = _crt_args(mu, 2)[1]
    return struct.unpack("<Q", mu.mem_read(value, 8))[0]


def saved_bytes(mu, raw):
    return bytes(mu.mem_read(raw, _crt_args(mu, 2)[1] & 0xffffffff))


def noop(mu):
    return 0


CASES = [
    case("ErrorCleanup", [{"args": [], "setup": registry(readers=r, writers=w)}
                          for r in (-1, 0, 1, 5) for w in (-1, 0, 1, 3)]),
    case("SetInAutoExec", [[0], [1]]),
    case("FindMalleableVar", [lookup(name, chain, wait)
         for name in (b"", b"R_sMP", b"ui_foo", b"X", b"hello\x92", b"very_long_name_" * 16)
         for chain in ([], [name], [b"unrelated", name.swapcase()], [b"other", b"mismatch"])
         for wait in (0, 1)], ret="uint64"),
    case("Sort", [{"args": [], "setup": registry(n, sorting=s)} for n in (0, 1, 5) for s in (0, 1)],
         fakes={"sub_140129020": noop}, observe={"sub_140129020": "qqqq"}),
    case("ForEach", [{"args": [CALLBACK, USER], "setup": registry(n, ready, writers=wait)}
                     for n in (0, 1, 4) for ready in (0, 1) for wait in (0, 1)],
         fakes={"sub_140129020": noop, CALLBACK: noop}, observe={"sub_140129020": "qqqq", CALLBACK: "qq"}),
    case("Init", [{"args": [], "setup": registry()}], fakes={"Dvar_AddCommands": noop}, observe={"Dvar_AddCommands": ""}),
    case("ResetScriptInfo", [{"args": [], "setup": registry(n, writers=w)} for n in (0, 1, 5) for w in (0, 1)]),
    case("ResetDvars", [{"args": [mask, source], "setup": registry(n, writers=w)}
                        for mask in (0, 1, 0x10, 0xFFFFFFFF) for source in (0, 2)
                        for n in (0, 1, 5) for w in (0, 1)],
         fakes={"Dvar_SetVariant": noop}, observe={"Dvar_SetVariant": "qvi"}),
    case("SaveDvars", [{"args": [FILE, mask], "setup": save_setup} for mask in (0, 1, 0x10, 0x100, 0xFFFFFFFF)],
         fakes={"MemFile_WriteData": noop, "Dvar_ValueToString": format_value},
         observe={"MemFile_WriteData": ("q", "i", saved_bytes), "Dvar_ValueToString": "qv"}),
    case("Shutdown", [shutdown(p) for p in ((0, 0, 0), (1, 2, 3), (1, 1, 1), (1, 1, 2),
                                            (1, 2, 1), (1, 2, 2), (1, 0, 0), (0, 1, 0), (0, 0, 1))] +
         [shutdown((1, 2, 3), readers=1), shutdown((1, 2, 3), writers=1)],
         fakes={"Sys_TempPriorityAtLeastNormalBegin": begin_priority,
                "Sys_TempPriorityAtLeastNormalEnd": noop, "FreeString": noop},
         observe={"Sys_TempPriorityAtLeastNormalBegin": "", "Sys_TempPriorityAtLeastNormalEnd": "v", "FreeString": "q"}),
]
