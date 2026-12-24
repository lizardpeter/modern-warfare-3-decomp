"""P0021: voice chat leaves the Windows recording devices alone, and winvoice_mic_mute mutes the game's own microphone
(records/patches.tsv)."""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "differential"))
import test_cl_voice as cv  # noqa: E402
import test_win_voice as wv  # noqa: E402
from harness import OBJECTS  # noqa: E402

PATCH = "P0021"
BUILDS = ["iw5mp_ship"]
MUTE_DVAR = 0x148A8D4D0
DVAR = OBJECTS + 0xC00


def check_no_recording_device_is_saved(ctx):
    """Mixer_InitWaveInLineInfo saves no line and calls no winmm function, so Voice_Init's level and mute loops, the
    voice frame's level re-apply and Voice_Shutdown's restore (which walk only the saved lines) change no device."""
    from test_online import installed_redirect
    entry = ctx.original("Mixer_InitWaveInLineInfo")
    ctx.imports(wv.IMPORTS)
    saved = 0
    for i, case in enumerate(wv.inputs()):
        want = ctx.m.call(entry, [], "void", setup=case["setup"])
        assert not isinstance(want[0], str), want[0]
        saved += any(want[2].get(wv.TABLE + 20 * k, b"\0") != b"\0" for k in range(8))
        with installed_redirect(ctx, entry):
            got = ctx.m.call(entry, [], "void", setup=case["setup"])
        assert not isinstance(got[0], str), f"input {i}: {got[0]}"
        winmm = [n for n in ctx.m.imports_called if n.lower().startswith("winmm.dll!")]
        assert not winmm, f"input {i}: called {winmm}"
        table = bytes(ctx.m.mu.mem_read(wv.TABLE, 0xA0 + 0x50))
        assert table[:0xA0] == bytes(0xA0), f"input {i}: a line was saved or kept"
        assert not [a for a in got[2] if wv.TABLE + 0xA0 <= a < wv.TABLE + 0xF0], f"input {i}: wrote past the table"
    assert saved > 10, f"the original saved lines in only {saved} inputs: no test"


def run_send(ctx, entry, case, mute):
    def setup(w):
        case["setup"](w)
        if mute is None:
            w.write(MUTE_DVAR, bytes(8))
        else:
            w.write(DVAR, bytes(0x10) + bytes([mute]) + bytes(15))
            w.write(MUTE_DVAR, struct.pack("<Q", DVAR))
    fakes = ctx.hooks(cv.CASES[0]["fakes"])
    observe = ctx.hooks(cv.CASES[0]["observe"])
    result, _, writes, observed = ctx.m.call(entry, case["args"], "int", setup=setup, fakes=fakes, observe=observe)
    assert not isinstance(result, str), result
    return result, {a: v for a, v in writes.items() if not OBJECTS <= a < OBJECTS + 0x10000}, observed


def check_mute_drops_the_microphone(ctx):
    """With winvoice_mic_mute set nothing is queued or sent. Unset (or before Voice_Init registers it), the packet is queued as
    the original queues it. P0043 changes when the queue goes out: not from here, unless it is full."""
    from test_online import installed_redirect
    entry = ctx.original("Client_SendVoiceData")
    queued = 0
    for case in cv.inputs():
        want = run_send(ctx, entry, case, None)
        size, original_sent = case["args"][0], bool(want[2])
        with installed_redirect(ctx, entry):
            for mute in (None, 0):
                result, writes, observed = run_send(ctx, entry, case, mute)
                if size > 254:  # more than a listener takes
                    assert (result, writes, observed) == (0, {}, []), (result, observed)
                    continue
                assert result == want[0] and not observed, (mute, result, observed)
                data = {a: v for a, v in want[1].items() if a < cv.COUNT & ~7}
                assert {a: v for a, v in writes.items() if a < cv.COUNT & ~7} == data
                if not original_sent and size > 0:
                    assert writes == want[1]
            result, writes, observed = run_send(ctx, entry, case, 1)
        assert result == size, result
        assert not writes and not observed, (writes, observed)
        queued += bool(want[1])
    assert queued > 10, "the original queued nothing: no test"


CHECKS = [check_no_recording_device_is_saved, check_mute_drops_the_microphone]
