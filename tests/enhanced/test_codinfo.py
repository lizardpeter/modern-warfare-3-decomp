"""P0037 (B0031): at connect, a server sets only the client dvars the Store lets it set later.

Names are dvars with assorted flags (flagged 0x8 or 0x10 for codinfo, archived, cheat, none), names on the Store's
allow-list (sub_140313730, faked) and names with no dvar. For each:
- the Store's own CG_ParseSingleCodInfo (1400A86B0) sets it or not, and the enhanced CG_ParseCodInfo makes the same
  decision for the same pair at connect;
- the enhanced CG_ParseCodInfo is the original otherwise: a local server, an empty name and demo playback as before.
"""
import struct

from unicorn import x86_const as X

import test_cg_servercmds_mp as T

BUILDS = ["iw5mp_ship"]
PATCH = "P0037"
NAMES = [(b"g_gametype", 0x8, False), (b"scr_war_timelimit", 0x10, False), (b"cg_fov", 0x44, False),
         (b"cg_hudGrenadeIconWidth", 0x1, False), (b"fs_game", 0x0, False), (b"cg_thirdPerson", 0x4, False),
         (b"g_hardcore", 0x18, False), (b"listed_one", None, True), (b"unknown_dvar", None, False),
         (b"cl_listed_flagless", 0x0, True), (b"sv_cheats", 0x8, True)]


def fakes(ctx, sets, state):
    def find(mu):
        name = ctx.m.read_cstr(mu.reg_read(X.UC_X86_REG_RCX))
        return state["dvars"].get(name, 0)

    def listed(mu):
        name = ctx.m.read_cstr(mu.reg_read(X.UC_X86_REG_RCX))
        return int(any(n == name and l for n, _, l in NAMES))

    def set_dvar(mu):
        sets.append((ctx.m.read_cstr(mu.reg_read(X.UC_X86_REG_RCX)), ctx.m.read_cstr(mu.reg_read(X.UC_X86_REG_RDX))))
        return None
    return ctx.hooks({"CL_GetConfigString": T.config_string, "CL_Demo_IsPlaying": lambda mu: T.STATE["demo"],
                      "CL_Demo_GetAdjustedTimeForCodInfoDvar": T.adjusted, "Dvar_FindMalleableVar": find,
                      "sub_140313730": listed,
                      "Dvar_SetFromStringByName": set_dvar})


def setup_for(pairs, state, local=0, demo=0):
    base = T.case(pairs, local, demo)["setup"]

    def run(w):
        base(w)
        state["dvars"] = {n: w.alloc(b"\0" * 8 + struct.pack("<IBB2x", f, 7, 0) + b"\0" * 16)
                          for n, f, _ in NAMES if f is not None}
    return run


def check_same_decision_as_the_stores_update_path(ctx):
    pairs = [(n, b"v_" + n) for n, _, _ in NAMES]
    state, got = {}, []
    r = ctx.m.call(ctx.enhanced("CG_ParseCodInfo"), [0], "void", setup_for(pairs, state), fakes(ctx, got, state), {})
    assert not isinstance(r[0], str), r[0]
    want = []
    for i in range(len(pairs)):
        sets = []
        r = ctx.m.call(ctx.original("CG_ParseSingleCodInfo"), [0, i], "void", setup_for(pairs, state),
                       fakes(ctx, sets, state), {})
        assert not isinstance(r[0], str), r[0]
        want += sets
    assert got == want, (got, want)
    allowed = {n for n, _ in got}
    assert b"g_gametype" in allowed and b"listed_one" in allowed and b"fs_game" not in allowed
    assert b"cg_hudGrenadeIconWidth" not in allowed and b"unknown_dvar" not in allowed, allowed


def check_rest_is_the_original(ctx):
    for kw, pairs in (({"local": 1}, [(b"g_gametype", b"war")]), ({}, [(b"g_gametype", b"a"), (b"", b"x"),
                                                                       (b"g_hardcore", b"1")]),
                      ({"demo": 1}, [(b"g_gametype", b"war"), (b"sv_cheats", b"1")]), ({}, [])):
        state, got = {}, []
        r = ctx.m.call(ctx.enhanced("CG_ParseCodInfo"), [0], "void", setup_for(pairs, state, **kw),
                       fakes(ctx, got, state), {})
        assert not isinstance(r[0], str), r[0]
        want = []
        if not kw.get("local"):
            for n, v in pairs:
                if not n:
                    break  # the first empty name ends the list
                want.append((n, b"adjusted" if kw.get("demo") else v))
        assert got == want, (kw, got, want)


CHECKS = [check_same_decision_as_the_stores_update_path, check_rest_is_the_original]
