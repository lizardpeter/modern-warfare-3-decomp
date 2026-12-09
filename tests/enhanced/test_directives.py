"""P0036 (B0030): a [{directive}] can't write past its buffer.

- The original, given a 1000-character directive, writes past its 256-byte directive buffer up to its return address
  and faults returning to 0x4141414141414141; the enhanced build never writes outside its destination, and drops the
  directive whole.
- Directives of up to 255 characters, and everything else, are the original's: the differential test's 240 inputs
  give the same destination and the same ProcessStringDirective calls.
- A long directive dropped, the text around it and the next directive still come out.
"""
import struct

import test_ui_shared as T
from unicorn import x86_const as X

BUILDS = ["iw5mp_ship"]
PATCH = "P0036"


def run(ctx, fn, src, size=256, observe=True):
    calls = []

    def process(mu):
        calls.append(ctx.m.read_cstr(mu.reg_read(X.UC_X86_REG_RDX)))
        return T.process(mu)
    dest = bytearray(b"\xCD" * size + T.GUARD)
    r = ctx.m.call(fn, [0, src + b"\0", dest, size], "void", None, ctx.hooks({"ProcessStringDirective": process}), {})
    return r, calls


def check_original_overflows(ctx):
    src = b"[{" + b"A" * 1000 + b"}]"
    r, _ = run(ctx, ctx.original("UI_ReplaceDirective"), src)
    # 1000 'A's run past the 256-byte directive buffer, the result buffer and the saved registers into the return
    # address: the original returns to 0x4141414141414141
    assert isinstance(r[0], str) and "fault" in r[0], r[0]
    r2, calls = run(ctx, ctx.enhanced("UI_ReplaceDirective"), src)
    assert not isinstance(r2[0], str), r2[0]
    dest = r2[1][1]
    assert dest[:1] == b"\0" and dest[256:] == T.GUARD and calls == [], (dest[:8], calls)


def check_same_as_original_within_bounds(ctx):
    for i, inp in enumerate(T.inputs()):
        a = list(inp["args"])
        want_calls, got_calls = [], []

        def rec(store):
            def f(mu):
                store.append(ctx.m.read_cstr(mu.reg_read(X.UC_X86_REG_RDX)))
                return T.process(mu)
            return f
        want = ctx.m.call(ctx.original("UI_ReplaceDirective"), [a[0], a[1], bytearray(a[2]), a[3]], "void", None,
                          ctx.hooks({"ProcessStringDirective": rec(want_calls)}), {})
        got = ctx.m.call(ctx.enhanced("UI_ReplaceDirective"), [a[0], a[1], bytearray(a[2]), a[3]], "void", None,
                         ctx.hooks({"ProcessStringDirective": rec(got_calls)}), {})
        assert got[1] == want[1] and got_calls == want_calls, f"input {i}"


def check_long_directive_dropped(ctx):
    src = b"before [{" + b"x" * 400 + b"}] mid [{+attack}] after"
    r, calls = run(ctx, ctx.enhanced("UI_ReplaceDirective"), src)
    assert not isinstance(r[0], str), r[0]
    out = r[1][1].split(b"\0")[0]
    assert out == b"before  mid <+ATTACK> after", out
    assert calls == [b"+attack"] and r[1][1][256:] == T.GUARD, calls
    r, calls = run(ctx, ctx.enhanced("UI_ReplaceDirective"), b"[{" + b"y" * 255 + b"}]")
    assert calls == [b"y" * 255], "a 255-character directive is kept"


CHECKS = [check_original_overflows, check_same_as_original_within_bounds, check_long_directive_dropped]
