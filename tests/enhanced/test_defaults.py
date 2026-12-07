"""P0026 (B0016, B0017): the enhanced defaults and the player's field of view, kept from the game's own configs and
from the server.

- The loader's hooks: Com_ExecStartupConfigs' call that puts "exec default_mp.cfg" in the command buffer, and the
  server command parser's Dvar_SetFromStringByName (CG_SetClientDvarFromServer inlined), each a direct call to the
  verified callee.
- After "exec default_mp.cfg" (whose default_mp_gamesettings.cfg sets cg_fovscale 1), the enhanced defaults are set
  again: r_vsync 0, cg_fovScale 1.6, before anything the caller adds next (the player's config_mp.cfg).
- A client dvar the server sets reaches Dvar_SetFromStringByName unchanged, except cg_fov and cg_fovScale (any case).
"""
import struct

from unicorn import x86_const as x86

from runtime_link import CALL_HOOK_SIZE, CALL_HOOKS

BUILDS = ["iw5mp_ship"]
PATCH = "P0026"
CALLS = []


def hook(name):
    return next(h for h in CALL_HOOKS if h.hook == name)


def check_hooks_in_the_table(ctx):
    table = ctx.recon.exports["iw5_call_hooks"]
    base = ctx.original("Cbuf_AddText") - 0x25E800
    entries = {}
    for i in range(struct.unpack("<Q", bytes(ctx.m.mu.mem_read(table, 8)))[0]):
        rva, target, original = struct.unpack("<QQ5s3x", bytes(ctx.m.mu.mem_read(table + 8 + CALL_HOOK_SIZE * i,
                                                                                   CALL_HOOK_SIZE)))
        entries[rva] = (target, original)
    for name, callee in (("Enhanced_ExecDefaultConfigs", "Cbuf_AddText"),
                         ("Enhanced_SetClientDvarFromServer", "Dvar_SetFromStringByName")):
        h = hook(name)
        target, original = entries[h.site]
        assert target == ctx.enhanced(name), name
        assert struct.unpack("<Bi", original) == (0xE8, ctx.original(callee) - (base + h.site + 5)), name


def record(kind, regs):
    def fn(mu):
        CALLS.append((kind,) + tuple(ctx_read(mu, r, t) for r, t in regs))
        return 0
    return fn


def ctx_read(mu, reg, kind):
    v = mu.reg_read(reg)
    if kind == "s":
        return CTX.m.read_cstr(v).decode()
    return v & 0xFFFFFFFF


CTX = None


def check_defaults_follow_default_mp(ctx):
    global CTX
    CTX = ctx
    CALLS.clear()
    fakes = ctx.hooks({"Cbuf_AddText": record("cbuf", [(x86.UC_X86_REG_RCX, "i"), (x86.UC_X86_REG_RDX, "s")])})
    r = ctx.m.call(ctx.enhanced("Enhanced_ExecDefaultConfigs"), [0, b"exec default_mp.cfg\n\0"], "void", None, fakes)
    assert not isinstance(r[0], str), r[0]
    assert CALLS == [("cbuf", 0, "exec default_mp.cfg\n"), ("cbuf", 0, "set r_vsync 0\nset cg_fovScale 1.6\n")], CALLS


def check_server_keeps_off_the_field_of_view(ctx):
    global CTX
    CTX = ctx
    fakes = ctx.hooks({"Dvar_SetFromStringByName": record("set", [(x86.UC_X86_REG_RCX, "s"),
                                                                   (x86.UC_X86_REG_RDX, "s")])})
    for name, value, kept in (("cg_fovScale", "1", True), ("CG_FOVSCALE", "1", True), ("cg_fov", "80", True),
                              ("cg_everyoneHearsEveryone", "1", False), ("cg_fovMin", "10", False),
                              ("g_compassShowEnemies", "0", False)):
        CALLS.clear()
        r = ctx.m.call(ctx.enhanced("Enhanced_SetClientDvarFromServer"),
                       [name.encode() + b"\0", value.encode() + b"\0"], "void", None, fakes)
        assert not isinstance(r[0], str), r[0]
        want = [] if kept else [("set", name, value)]
        assert CALLS == want, f"{name} {value}: {CALLS}"


CHECKS = [check_hooks_in_the_table, check_defaults_follow_default_mp, check_server_keeps_off_the_field_of_view]
