"""P0035 (B0029): a server can't change the dvars the player's config saves.

The server command's dvar set (CG_SetClientDvarFromServer, inlined at 1400A6639 behind the Store's 63-name allow-list)
goes through Enhanced_SetClientDvarFromServer: an existing dvar with DVAR_ARCHIVE (the grenade indicator's sizes are)
is left as it is; any other (cheat-flagged hardcore HUD dvars, plain ones, names no dvar has yet) is set as before;
cg_fov and cg_fovScale stay the player's (P0026).
"""
import struct

from unicorn import x86_const as X

BUILDS = ["iw5mp_ship"]
PATCH = "P0035"


def dvar_bytes(flags):
    return b"\0" * 8 + struct.pack("<IBB2x", flags, 1, 0) + b"\0" * 16


def check_archived_dvars_stay(ctx):
    for name, flags, sets in (("cg_hudGrenadeIconWidth", 0x1, False), ("cg_hudGrenadePointerPivot", 0x1, False),
                              ("cg_hudGrenadeIconOffset", 0x81, False), ("g_compassShowEnemies", 0x4, True),
                              ("cg_scoreboardPingGraph", 0x0, True), ("ui_opensummary", None, True),
                              ("cg_fovScale", 0x4, False), ("cg_fov", 0x44, False)):
        calls, state = [], {}

        def setup(w, flags=flags):
            state["dvar"] = w.alloc(dvar_bytes(flags)) if flags is not None else 0

        def find(mu):
            calls.append(("find", ctx.m.read_cstr(mu.reg_read(X.UC_X86_REG_RCX))))
            return state["dvar"]

        def set_dvar(mu):
            calls.append(("set", ctx.m.read_cstr(mu.reg_read(X.UC_X86_REG_RCX)),
                          ctx.m.read_cstr(mu.reg_read(X.UC_X86_REG_RDX))))
            return 0
        fakes = ctx.hooks({"Dvar_FindMalleableVar": find, "Dvar_SetFromStringByName": set_dvar})
        r = ctx.m.call(ctx.enhanced("Enhanced_SetClientDvarFromServer"), [name.encode() + b"\0", b"7\0"], "void",
                       setup, fakes, {})
        assert not isinstance(r[0], str), r[0]
        made = [c for c in calls if c[0] == "set"]
        want = [("set", name.encode(), b"7")] if sets else []
        assert made == want, (name, calls)


CHECKS = [check_archived_dvars_stay]
