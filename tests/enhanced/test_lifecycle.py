"""Exercise the original Com_Init from the patched startup call."""
import struct

from unicorn.x86_const import UC_X86_REG_RSP

from runtime_link import CALL_HOOK_SIZE, CALL_HOOKS

ENGINE_INIT = CALL_HOOKS[0]
ENGINE_INIT_CALL_RVA, ENGINE_INIT_RVA, ENGINE_INIT_HOOK = ENGINE_INIT.site, ENGINE_INIT.callee, ENGINE_INIT.hook

BUILDS = ("iw5mp_ship",)
PATCH = "P0014"


def check_engine_ready_follows_successful_com_init(ctx):
    m = ctx.m
    hooks = ctx.recon.exports["iw5_call_hooks"]
    assert struct.unpack("<Q", m.mu.mem_read(hooks, 8))[0] == len(CALL_HOOKS)
    rva, target, original = struct.unpack("<QQ5s3x", m.mu.mem_read(hooks + 8, CALL_HOOK_SIZE))
    base = ctx.original("Com_Init") - ENGINE_INIT_RVA
    call = base + rva
    com_init = base + ENGINE_INIT_RVA
    callback = ctx.enhanced("Enhanced_OnEngineReady")
    assert rva == ENGINE_INIT_CALL_RVA and target == ctx.enhanced(ENGINE_INIT_HOOK)
    assert struct.unpack("<Bi", original) == (0xE8, com_init - (call + 5))

    # Start with a Win64 frame and execute WinMain's actual call site. Stop at
    # the next instruction so this test needs neither game assets nor a window.
    observed = {com_init: "s", 0x14026D290: "s", 0x14026B510: "", 0x14026E840: "",
                callback: "", call + 5: "", 0x14033AC60: ""}
    command_line = b"+set com_maxfps 125"
    common = {0x140288F40: lambda mu: 0, 0x14026D290: lambda mu: 0,
              0x14026B510: lambda mu: 0, 0x14026E840: lambda mu: 0,
              0x14031BDA0: lambda mu: 0, 0x14033AC60: lambda mu: m.end_call()}

    # An ordinary caller enters with RSP == 8 mod 16. WinMain has already
    # allocated its frame at the hook site, so provide the same stack layout.
    def enter_winmain_frame(mu):
        mu.reg_write(UC_X86_REG_RSP, mu.reg_read(UC_X86_REG_RSP) - 40)

    def check_callback_stack(mu):
        assert mu.reg_read(UC_X86_REG_RSP) % 16 == 8

    at = {call: enter_winmain_frame, callback: check_callback_stack,
          call + 5: lambda mu: m.end_call()}
    patched = struct.pack("<Bi", 0xE8, target - (call + 5))
    m.patch_code(call, patched)
    try:
        success = m.call(call, [command_line + b"\0"], "void",
                         fakes={**common, 0x14043BD56: lambda mu: 0}, observe=observed, at=at)
        assert not isinstance(success[0], str), success[0]
        assert success[3] == [(com_init, command_line), (0x14026D290, command_line),
                              (0x14026B510,), (0x14026E840,), (callback,), (call + 5,)]

        failure = m.call(call, [command_line + b"\0"], "void",
                         fakes={**common, 0x14043BD56: lambda mu: 1}, observe=observed, at=at)
        assert not isinstance(failure[0], str), failure[0]
        assert failure[3] == [(com_init, command_line), (0x14033AC60,)]
    finally:
        m.patch_code(call, original)


CHECKS = [check_engine_ready_follows_successful_com_init]
