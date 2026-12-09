"""cgame_mp/cg_servercmds_mp.cpp: CG_ParseCodInfo (Store 1400A7640).

CL_GetConfigString returns the case's config strings (empty for any it doesn't give), CL_Demo_IsPlaying the case's
flag, CL_Demo_GetAdjustedTimeForCodInfoDvar a marked copy of the value; Dvar_SetFromStringByName is logged. Inputs:
a local server, no pairs, 1, several and all 200 pairs, an empty name partway, demo playback.
"""
import random

from unicorn import x86_const as X

rng = random.Random(9033)
CGS_LOCAL_SERVER = 0x1406D5D80 + 0x20
STATE = {}


def config_string(mu):
    return STATE["cs"].get(mu.reg_read(X.UC_X86_REG_RCX) & 0xFFFFFFFF, STATE["empty"])


def adjusted(mu):
    return STATE["adjusted"]


def case(pairs, local=0, demo=0):
    def run(w):
        STATE["demo"] = demo
        STATE["empty"] = w.alloc(b"\0")
        STATE["adjusted"] = w.alloc(b"adjusted\0")
        STATE["cs"] = {}
        for i, (name, value) in enumerate(pairs):
            STATE["cs"][18 + i] = w.alloc(name + b"\0")
            STATE["cs"][218 + i] = w.alloc(value + b"\0")
        w.u32(CGS_LOCAL_SERVER, local)
    return {"args": [0], "setup": run}


def inputs():
    out = [case([]), case([(b"g_gametype", b"war")]), case([(b"a", b"1"), (b"b", b"2"), (b"c", b"3")]),
           case([(b"a", b"1")], local=1), case([(b"a", b"1"), (b"", b"x"), (b"c", b"3")]),
           case([(b"a", b"1"), (b"b", b"2")], demo=1), case([(b"x%d" % i, b"%d" % i) for i in range(200)]),
           case([(b"fs_game", b"../../evil"), (b"cg_fov", b"80")])]
    for _ in range(30):
        n = rng.randrange(0, 12)
        out.append(case([(b"d%d" % rng.randrange(1000), b"v%d" % rng.randrange(1000)) for _ in range(n)],
                        local=rng.randrange(2) * rng.randrange(2), demo=rng.randrange(2)))
    return out


CASES = [
    {"name": "CG_ParseCodInfo", "ret": "void", "builds": ["iw5mp_ship"], "inputs": inputs(),
     "fakes": {"CL_GetConfigString": config_string, "CL_Demo_IsPlaying": lambda mu: STATE["demo"],
               "CL_Demo_GetAdjustedTimeForCodInfoDvar": adjusted, "Dvar_SetFromStringByName": lambda mu: None},
     "observe": {"CL_GetConfigString": "i", "CL_Demo_GetAdjustedTimeForCodInfoDvar": "ss",
                 "Dvar_SetFromStringByName": "ss"}},
]
