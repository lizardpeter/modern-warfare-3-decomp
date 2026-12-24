"""Putting the Vulkan renderer in place (enhanced/gfx_vk/engine/install.cpp): only when the command line asks for it, and
only when every function that calls Direct3D has its replacement."""
import struct

import symbols


def _ends(ctx, line):
    """What Enhanced_ChooseRenderer does with a command line: what it told Windows, and the exe's code it wrote."""
    from unicorn import x86_const as x86
    seen = []

    def model(value, note=None):
        def run(m, mu):
            if note:
                seen.append(note)
            mu.reg_write(x86.UC_X86_REG_RAX, value)
        return run, 0
    ctx.imports({"user32.dll!MessageBoxA": model(1, "message"),
                 "kernel32.dll!TerminateProcess": model(1, "ended"),
                 "kernel32.dll!GetCurrentProcess": model(0xFFFFFFFFFFFFFFFF),
                 "kernel32.dll!GetModuleHandleA": model(0x140000000),
                 "kernel32.dll!VirtualProtect": model(1),
                 "kernel32.dll!OutputDebugStringA": model(0),
                 "kernel32.dll!FlushInstructionCache": model(1)})
    value, _, writes, _ = ctx.m.call(ctx.enhanced("Enhanced_ChooseRenderer"), [line], ret="void")
    assert not str(value).startswith("fault"), f"{line}: {value}"
    return seen, {a: b for a, b in writes.items() if 0x140001000 <= a < 0x140400000}


def check_only_when_asked(ctx):
    for line in (b"", b"+set fs_game mods\0", b"+set r_vulkan 0\0", b"+set r_vulkan_x 1\0", b"+set r_vulkan 1 +set r_vulkan 0\0",
                 b"r_vulkan\0"):
        seen, code = _ends(ctx, line or b"\0")
        assert not seen and not code, f"{line}: {seen}, {len(code)} bytes of the exe written"


def check_all_or_nothing(ctx):
    rows = [l.split("\t") for l in (symbols.ROOT / "records" / "vulkan.tsv").read_text().splitlines()[1:]]
    missing = sum(not r[2] for r in rows)
    for line in (b"+set r_vulkan 1\0", b'+set r_vulkan "1"\0', b"+set r_vulkan 0 +set r_vulkan  1\0"):
        seen, code = _ends(ctx, line)
        if missing:  # refused, with the reason, and the exe untouched
            assert seen == ["message", "ended"] and not code, f"{line}: {seen}, {len(code)} bytes of the exe written"
            continue
        assert not seen, f"{line}: {seen}"
        table = {int(r[0], 16): ctx.recon.exports[r[2]] for r in rows if r[2] != "-"}
        for va, target in table.items():
            got = b"".join(bytes(code.get(va + i, b"\0")) for i in range(14))
            assert got[:6] == bytes.fromhex("ff2500000000") and struct.unpack("<Q", got[6:])[0] == target, f"{va:X}"
        # writes are reported as whole aligned eight-byte words: the bytes after a jump must be the exe's still
        # and r_displayMode 0 stays: the jump over the call that makes it 1 is always taken (B0066)
        assert code.pop(0x1401D724E) == b"\xEB" and ctx.m.mu.mem_read(0x1401D724E, 1) == b"\x75", "the display mode's test"
        rest = [a for a, b in code.items() if not any(va <= a < va + 14 for va in table) and b != ctx.m.mu.mem_read(a, 1)]
        assert not rest, f"other code written: {[hex(a) for a in rest[:8]]}"


CHECKS = [check_only_when_asked, check_all_or_nothing]
