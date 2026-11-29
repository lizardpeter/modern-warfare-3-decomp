"""P0019: the build number in the menus only with ui_drawBuildNumber (archived, default off); the rest of
UI_RefreshViewport is the original's (records/patches.tsv)."""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "differential"))
import test_ui_main_mp as ui  # noqa: E402
from harness import OBJECTS  # noqa: E402

PATCH = "P0019"
BUILDS = ["iw5mp_ship"]
DVAR = OBJECTS + 0xA00


def run(ctx, entry, case, enabled):
    def register(mu):
        mu.mem_write(DVAR, bytes(0x10) + bytes([enabled]) + bytes(15))
        return DVAR
    fakes = ctx.hooks(dict(ui.CASES[0]["fakes"], Dvar_RegisterBool=register))
    observe = ctx.hooks(dict(ui.CASES[0]["observe"], Dvar_RegisterBool="sbis",
                             getBuildNumberAsInt="", va="s", sub_1400B48F0=""))
    names = {}
    for name in list(ui.CASES[0]["fakes"]) + ["Dvar_RegisterBool"]:
        for address in ctx.hooks({name: 0}):
            names[address] = name
    result, _, _, observed = ctx.m.call(entry, case["args"], "void", setup=case["setup"], fakes=fakes,
                                        observe=observe)
    assert not isinstance(result, str), result
    return [(names.get(c[0], hex(c[0])), *c[1:]) for c in observed]


def check_build_number_only_with_ui_drawBuildNumber(ctx):
    entry = ctx.original("UI_RefreshViewport")
    from test_online import installed_redirect
    drawn = 0
    for case in ui.inputs:
        original = run(ctx, entry, case, 0)
        with installed_redirect(ctx, entry):
            on = run(ctx, entry, case, 1)
            off = run(ctx, entry, case, 0)
        registrations = [c for c in on if c[0] == "Dvar_RegisterBool"]
        draws = any(c[0] == "UI_DrawText" for c in original)
        drawn += draws
        if draws:
            assert registrations == [("Dvar_RegisterBool", b"ui_drawBuildNumber", 0, 1,
                                      b"Draw the build number in the menus")], registrations
        assert [c for c in on if c[0] != "Dvar_RegisterBool"] == original, (on, original)
        # off: the original without the build number (its placement lookup through its draw)
        expected = original
        if draws:
            names = [c[0] for c in original]
            start, end = names.index("ScrPlace_GetActivePlacement"), names.index("UI_DrawText")
            expected = original[:start] + original[end + 1:]
        assert [c for c in off if c[0] != "Dvar_RegisterBool"] == expected, (off, expected)
    assert drawn, "no input drew the build number"


CHECKS = [check_build_number_only_with_ui_drawBuildNumber]
