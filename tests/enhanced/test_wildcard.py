"""P0030 (B0023): I_stricmpwild without recursion.

- Same match (0) or no match (nonzero) as the original on the differential test's patterns and on random patterns
  over a small alphabet, wherever the original doesn't read past the string ('?' left over at its end).
- '?' doesn't match a string's end.
- A pattern of 14 stars against 40 characters that never match finishes in a few thousand instructions; the
  original's recursion needs an exponential number of calls (B0023's evidence: over 200,000 instructions on 6 stars).
"""
import random

BUILDS = ["iw5mp_ship"]
PATCH = "P0030"
rng = random.Random(42)


def cstr(s):
    return s.encode("latin-1") + b"\0"


def original_reads_past(w, s):
    """The original lets '?' match the terminator and then reads on: those inputs aren't compared. A port of it
    that says when it would read a byte past the string."""
    def match(i, j):
        while True:
            cw = w[i] if i < len(w) else "\0"
            i += 1
            if cw == "*":
                if (w[i] if i < len(w) else "\0") == "\0":
                    return 0
                if j < len(s):
                    r = match(i - 1, j + 1)
                    if r is None or r == 0:
                        return r
                continue
            if j > len(s):
                return None
            cs = s[j] if j < len(s) else "\0"
            j += 1
            if cw != cs and cw != "?" and cw.lower() != cs.lower():
                return 1
            if cw == "\0":
                return 0
    return match(0, 0) is None


def pairs():
    fixed = [(w, s) for w in ["*", "", "a*", "*c", "a?c", "A*C", "*b*", "??", "?", "a*b*c", "*.ff", "mp_*", "**",
                              "abc", "ab?", "\x80*", "[{*"]
             for s in ["", "abc", "ABC", "ab", "abd", "a", "mp_dome", "code.ff", "aXbYc", "\x80\x81"]]
    rand = []
    for _ in range(400):
        w = "".join(rng.choice("ab*?A") for _ in range(rng.randrange(0, 7)))
        s = "".join(rng.choice("abAB") for _ in range(rng.randrange(0, 8)))
        rand.append((w, s))
    return fixed + rand


def check_same_matches(ctx):
    compared = 0
    for w, s in pairs():
        if "?" in w and original_reads_past(w, s):
            continue
        want = ctx.m.call(ctx.original("I_stricmpwild"), [cstr(w), cstr(s)], "int", None, {}, {})[0]
        got = ctx.m.call(ctx.enhanced("I_stricmpwild"), [cstr(w), cstr(s)], "int", None, {}, {})[0]
        assert not isinstance(want, str) and not isinstance(got, str), (w, s, want, got)
        assert (want == 0) == (got == 0), (w, s, want, got)
        compared += 1
    assert compared > 300, compared


def check_question_mark_needs_a_character(ctx):
    for w, s, match in (("a?", "a", False), ("a?", "ab", True), ("?", "", False), ("*?", "", False),
                        ("*?", "x", True), ("a*?", "a", False)):
        got = ctx.m.call(ctx.enhanced("I_stricmpwild"), [cstr(w), cstr(s)], "int", None, {}, {})[0]
        assert (got == 0) == match, (w, s, got)


def check_no_exponential_time(ctx):
    w, s = "*a" * 14 + "b", "a" * 40
    got = ctx.m.call(ctx.enhanced("I_stricmpwild"), [cstr(w), cstr(s)], "int", None, {}, {}, limit=200_000)
    assert got[0] == 1, got[0]
    w6 = "*a" * 6 + "b"
    want = ctx.m.call(ctx.original("I_stricmpwild"), [cstr(w6), cstr(s)], "int", None, {}, {}, limit=200_000)
    assert isinstance(want[0], str), f"the original finished 6 stars in under 200,000 instructions: {want[0]}"


CHECKS = [check_same_matches, check_question_mark_needs_a_character, check_no_exponential_time]
