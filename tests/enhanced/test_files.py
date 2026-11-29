"""P0020: the file system starts from the game's folder, not the working directory (records/patches.tsv)."""
import struct
from unicorn import x86_const as X
import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "differential"))
from harness import OBJECTS  # noqa: E402

PATCH = "P0020"
BUILDS = ["iw5mp_ship"]
CWD = 0x148A38470


def check_cwd_is_the_game_folder(ctx):
    from test_online import installed_redirect
    entry = ctx.original("Sys_Cwd")
    for folder in (b"C:\\Games\\Call of Duty MW3", b"D:\\" + b"y" * 300):
        def install_path(mu):
            mu.mem_write(OBJECTS + 0x100, folder + b"\0")
            return OBJECTS + 0x100
        ctx.imports({"api-ms-win-crt-stdio-l1-1-0.dll!_getcwd": (
            lambda m, mu: (_ for _ in ()).throw(AssertionError("_getcwd called")), 0)})
        with installed_redirect(ctx, entry):
            result, _, writes, _ = ctx.m.call(entry, [], "uint64",
                                              fakes=ctx.hooks({"Sys_DefaultInstallPath": install_path}))
        assert result == CWD, hex(result)
        text = bytes(writes.get(CWD + i, b"\xaa")[0] for i in range(256))
        expected = folder[:255]
        assert text[:len(expected)] == expected and text[len(expected)] == 0, text


CHECKS = [check_cwd_is_the_game_folder]
