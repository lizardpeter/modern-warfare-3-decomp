"""File suffixes, class prefixes, lean, and Store info strings."""
import random

from harness import OBJECTS


def case(name, inputs, ret="int", **kw):
    return {"name": name, "inputs": inputs, "ret": ret, "builds": ["iw5mp_ship"], **kw}


def text(s):
    return s.encode("latin1") + b"\0"


def info(s):
    return text(s.replace("/", chr(92)))


def inplace(w):
    w.write(OBJECTS, text("a/b.c/file.old.new"))


def buffers(index, thread):
    def init(w):
        w.u32(0x148A06F08, index)
        w.u8(OBJECTS, thread)
        for address in (0x1489FAED0, 0x1489FEED0, 0x148A02ED0):
            w.write(address + (1 - index) * 8192, b"\xcc" * 32)
    return init


PATHS = ["", ".", "..", ".file", "a.b.c", ".a/b", "a..", "a/b.", "/file", "a/.hidden", "one/two/three/",
         "dir.file/folder/name.test.", "c:/folder/file.abc", "x" * 250 + ".dds"]
PATHS += [s.replace("/", chr(92)) for s in PATHS if "/" in s] + ["a.b/c\\d.e/f", "c:\\a.b/c.d"]
CLASSES = [stem + suffix for stem in ("", "actor", "Actor", "node", "dyn", "actor_long", "vehicle")
           for suffix in ("", "_", "_foo", "s", "2", "\xff")]
INFO = ["", "a/123", "/a/123/b/456", "/a/1/a/2", "/A/FOO/a/bar", "/a//b/7", "//b", "/b/2/a/", "/a", "/a/1/b"]
KEYS = ["", "a", "A", "b", "ab", "a/b"]
RNG = random.Random(0x31a8f0)
CASES = [
    case("ColorIndex", [[i] for i in range(256)], "uchar"),
    case("Com_GetExtensionSubString", [[text(s)] for s in PATHS], "uint64"),
    case("Com_GetFilenameSubString", [[text(s)] for s in PATHS], "uint64"),
    case("Com_StripExtension", [[text(s), b"\xcc" * 300] for s in PATHS] +
         [{"args": [OBJECTS, OBJECTS], "setup": inplace}], "void"),
    case("GetLeanFraction", [[("f", x)] for x in
         [-0., 0., -1., 1., -2., 2., 1e-40, float("inf"), float("-inf"), float("nan")] +
         [RNG.uniform(-2., 2.) for _ in range(128)]], "float"),
    case("Info_Validate", [[text(s)] for s in ("", "ok", "x;y", 'a"b', ";", '"', "/a/b", "text\n")]),
    case("Info_RemoveKey_Big", [[info(s).ljust(64, b"\xcc"), info(k)] for s in INFO for k in KEYS] +
         [[info("/a/" + "v" * 8188), info("a")]], "void"),
    case("Info_ValueForKey", [{"args": [info(s), info(k)], "setup": buffers(i, t)}
         for s in INFO for k in KEYS for i in range(2) for t in (0, 1, 2)] +
         [[0, info("a")], [info("/a/1"), 0]], "cstr",
         fakes={"Sys_IsMainThread": lambda mu: int(mu.mem_read(OBJECTS, 1)[0] == 1),
                "Sys_IsServerThread": lambda mu: int(mu.mem_read(OBJECTS, 1)[0] == 2)},
         observe={"Sys_IsMainThread": "", "Sys_IsServerThread": ""}),
    case("IsParentClassname", [[text(s), text(p)] for s in CLASSES for p in ("", "actor", "Actor", "node", "dyn")]),
] + [case(name, [[text(s)] for s in CLASSES]) for name in ("IsActorClassname", "IsDynClassname", "IsNodeClassname")]
