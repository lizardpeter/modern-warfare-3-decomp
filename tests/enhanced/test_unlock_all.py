"""P0047: unlockall raises the stats to what the game's own tables ask, through the game's own functions.

- In a match, or before the stats are loaded, it changes nothing.
- It raises: a value that is higher already stays. Names without a rank or a tier, the tables' heading rows and "none"
  are left out (the game ends with an error for a name playerdata.def doesn't have).
- Then the stats are saved, in the order the game does it.
"""
import struct

BUILDS = ["iw5mp_ship"]
PATCH = "P0047"

TABLES = {
    "mp/allChallengesTable.csv": [
        ["ref", "", "", "", "", ""],
        ["ch_one", "", "", "", "", "", "5", "100"],
        ["ch_three", "", "", "", "", "", "10", "1", "50", "2", "250", "3"],
        ["", "", "", "", "", "", "7", "1"],
    ],
    "mp/statstable.csv": [
        ["0", "", "weapon_assault", "", "iw5_m4"], ["1", "", "weapon_other", "", "briefcase"], ["2", "", "weapon_smg", "", ""],
        ["3", "", "specialty", "", "specialty_x"],
    ],
    "mp/weaponRankTable.csv": [["weapon_assault", "30"], ["30", "179600"]],
    "mp/killstreakTable.csv": [["", "name"], ["1", "none"], ["2", "uav"], ["3", "all_perks_bonus"], ["4", "nuke"]],
    "mp/perkTable.csv": [["", "ref", "", "", "", "slot"], ["", "specialty_a", "", "", "", "perk1"],
                         ["", "specialty_juiced", "", "", "", "perk4"]],
}
EXPECTED = {
    ("prestige",): 20, ("experience",): 1746200, ("challengeState", "ch_one"): 2, ("challengeProgress", "ch_one"): 5,
    ("challengeState", "ch_three"): 4, ("challengeProgress", "ch_three"): 250,
    **{(field, f"ch_prPurchase_title{n}"): value for n in (1, 2, 3)
       for field, value in (("challengeState", 2), ("challengeProgress", 1))},
    ("weaponRank", "iw5_m4"): 30, ("weaponXP", "iw5_m4"): 179600, ("killstreakUnlocked", "uav"): True,
    ("killstreakUnlocked", "nuke"): True, ("deathstreakUnlocked", "specialty_juiced"): True,
    ("extraCustomClassesPrestige",): 10, ("prestigeShopTokens",): 7,
}
SAVED = ["LiveStorage_StatsWriteNeeded", "GamerProfile_UpdateProfileFromStats", "GamerProfile_UpdateProfileAndSaveIfNeeded",
         "LiveStorage_SaveStats"]


def play(ctx, stats, connected=0, loaded=True):
    """Runs the command on a model of the stats and the tables; returns the calls made after the last change."""
    import symbols
    from unicorn import x86_const as x86
    names, calls, strings = list(TABLES), [], {}

    def arg(mu, n):
        if n < 4:
            return mu.reg_read((x86.UC_X86_REG_RCX, x86.UC_X86_REG_RDX, x86.UC_X86_REG_R8, x86.UC_X86_REG_R9)[n])
        return u64(mu, mu.reg_read(x86.UC_X86_REG_RSP) + 8 + n * 8)

    def u64(mu, va):
        return struct.unpack("<Q", mu.mem_read(va, 8))[0]

    def text(mu, va):
        return bytes(mu.mem_read(va, 64)).split(b"\0")[0].decode()

    def path(mu):
        return tuple(text(mu, u64(mu, arg(mu, 0) + 8 * i)) for i in range(arg(mu, 1) & 0xFFFFFFFF))

    def asset(mu):
        mu.mem_write(arg(mu, 1), struct.pack("<Q", 1 + names.index(text(mu, arg(mu, 0)))))
        return 0

    def rows(mu):
        return TABLES[names[arg(mu, 0) - 1]]

    def cell(mu):
        row = rows(mu)[arg(mu, 1) & 0xFFFFFFFF]
        column = arg(mu, 2) & 0xFFFFFFFF
        return strings[row[column] if column < len(row) else ""]

    def lookup(mu):
        value = text(mu, arg(mu, 2))
        return strings[next((r[arg(mu, 3) & 0xFFFFFFFF] for r in rows(mu) if r[arg(mu, 1) & 0xFFFFFFFF] == value), "")]

    def put(key, value):
        calls.clear()
        stats[key] = value
        return 0

    def save(name):
        def fake(mu):
            calls.append(name)
            return 0
        return fake

    fakes = ctx.hooks({
        "LiveStorage_OpenPersistentData": lambda mu: int(loaded),
        "LiveStorage_DataGetInternalInt": lambda mu: stats.get(path(mu), 0),
        "LiveStorage_DataSetInternalInt": lambda mu: put(path(mu), arg(mu, 2) & 0xFFFFFFFF),
        "LiveStorage_PlayerDataGetArrayBoolByName": lambda mu: int(stats.get((text(mu, arg(mu, 1)), text(mu, arg(mu, 2))), 0)),
        "LiveStorage_PlayerDataSetArrayBoolByName":
            lambda mu: put((text(mu, arg(mu, 1)), text(mu, arg(mu, 2))), bool(arg(mu, 3) & 0xFF)),
        "StringTable_GetAsset": asset, "StringTable_GetRowCount": lambda mu: len(rows(mu)),
        "StringTable_GetColumnValueForRow": cell, "StringTable_Lookup": lookup,
        "CL_GetMaxXPMP": lambda mu: 1746200, "Con_Print": lambda mu: 0, **{name: save(name) for name in SAVED},
    })
    state = next(va for s, (va, kind) in symbols.table("iw5mp_ship").items() if "g_clientConnectionState" in s)

    def setup(w):
        w.u32(state, connected)
        for table in TABLES.values():
            for value in (v for row in table for v in row + [""]):
                if value not in strings:
                    strings[value] = w.cstr(value)

    r = ctx.m.call(ctx.enhanced("UnlockAll_f"), [], "void", setup, fakes)
    assert not isinstance(r[0], str), r[0]
    return calls


def check_unlocks(ctx):
    stats = {}
    saved = play(ctx, stats)
    assert stats == EXPECTED, {k: (stats.get(k), EXPECTED.get(k)) for k in stats.keys() | EXPECTED.keys()
                               if stats.get(k) != EXPECTED.get(k)}
    assert saved == SAVED, saved


def check_only_raises(ctx):
    stats = {("prestigeShopTokens",): 9, ("weaponXP", "iw5_m4"): 200000, ("challengeState", "ch_three"): 2,
             ("extraCustomClassesEntitlement",): 2}
    play(ctx, stats)
    assert stats == {**EXPECTED, ("prestigeShopTokens",): 9, ("weaponXP", "iw5_m4"): 200000,
                     ("extraCustomClassesEntitlement",): 2, ("extraCustomClassesPrestige",): 8}, stats


def check_refused(ctx):
    for connected, loaded in ((9, True), (0, False)):
        stats = {}
        assert play(ctx, stats, connected, loaded) == [] and stats == {}, (connected, loaded, stats)


CHECKS = [check_unlocks, check_only_raises, check_refused]
