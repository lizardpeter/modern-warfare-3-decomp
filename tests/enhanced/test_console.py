"""P0025: the console the Store build doesn't have (enhanced/client_mp/cl_console.cpp).

- The key below Escape (scan code 0x29) opens and closes it, auto-repeat doesn't toggle again, and the character the
  key types never reaches the game. While it's open, key presses, characters and mouse buttons go to it; key releases
  and Alt combinations still reach the game; closed, everything reaches the game unchanged.
- Typing edits the line; Enter runs it: a setting's name alone shows its value and default, a name and a value goes
  to the command buffer as "set ...", a command as typed (a leading / dropped); an unknown name is still sent, with
  a note. Up brings back the last line. Tab completes a command name, or extends to the common part and lists the
  matches.
- Drawn only while open, with the game's console font and white material, the line being typed included.
- The loader's second call hook points SCR_UpdateFrame's call to UI_RefreshFullscreen at a function that makes that
  call, then draws cg_drawFPS's counter (P0027) and the console.
- While it's open, IN_Frame gives the game no mouse movement.
"""
import struct

from runtime_link import CALL_HOOK_SIZE, CALL_HOOKS
from test_mouse import dll_static, frame_hooks
import test_mouse
import test_win_input as tw

BUILDS = ["iw5mp_ship"]
PATCH = "P0025"

WM_KEYDOWN, WM_KEYUP, WM_CHAR, WM_SYSKEYDOWN, WM_LBUTTONDOWN = 0x100, 0x101, 0x102, 0x104, 0x201
VK_RETURN, VK_TAB, VK_UP, VK_ESCAPE = 0x0D, 0x09, 0x26, 0x1B
TOGGLE = 0x29 << 16 | 1          # the key below Escape, first press
TOGGLE_REPEAT = TOGGLE | 1 << 30
CMD_FUNCTIONS = 0x144AA8908
CLS = 0x141128D10

# ConsoleState (static_asserts in cl_console.cpp)
INPUT_MAX, HISTORY, LINES, LINE_CHARS = 256, 32, 512, 192
OFF_INPUT = 40
OFF_HISTORY = OFF_INPUT + INPUT_MAX
OFF_LINES = OFF_HISTORY + INPUT_MAX * HISTORY
SIZE = OFF_LINES + LINES * (1 + LINE_CHARS)
CALLS = []


class Console:
    """A ConsoleState to put in the DLL before a call, and read back after it."""

    def __init__(self, open=False, text="", history=(), lines=()):
        self.open, self.eat, self.text, self.history, self.lines = open, False, text, list(history), list(lines)

    def pack(self):
        b = bytearray(SIZE)
        b[0], b[1], b[2] = int(self.open), int(self.eat), 1  # greeted: no welcome lines in the way
        struct.pack_into("<iiiiiii", b, 4, len(self.text), len(self.text), len(self.history),
                         len(self.history) % HISTORY, -1, len(self.lines), 0)
        b[OFF_INPUT:OFF_INPUT + len(self.text)] = self.text.encode()
        for i, h in enumerate(self.history):
            at = OFF_HISTORY + i * INPUT_MAX
            b[at:at + len(h)] = h.encode()
        for i, (kind, t) in enumerate(self.lines):
            at = OFF_LINES + i * (1 + LINE_CHARS)
            b[at] = kind
            b[at + 1:at + 1 + len(t)] = t.encode()
        return bytes(b)


def state(before, writes, base):
    after = bytes(writes.get(base + i, before[i:i + 1])[0] for i in range(SIZE))
    open_, eat = after[0], after[1]
    input_len, cursor, _, _, _, line_count = struct.unpack_from("<iiiiii", after, 4)
    text = after[OFF_INPUT:OFF_INPUT + input_len].decode()
    pending = struct.unpack_from("<Q", after, 32)[0]
    lines = []
    for n in range(max(0, line_count - LINES), line_count):
        at = OFF_LINES + (n % LINES) * (1 + LINE_CHARS)
        lines.append((after[at], after[at + 1:at + 1 + LINE_CHARS].split(b"\0")[0].decode()))
    return {"open": open_, "eat": eat, "input": text, "cursor": cursor, "lines": lines, "pending": pending}


def window_imports(ctx):
    def call_window_proc(m, mu):
        from unicorn import x86_const as x86
        CALLS.append(("game", mu.reg_read(x86.UC_X86_REG_R8)))  # (previous, hWnd, msg, ...)
        mu.reg_write(x86.UC_X86_REG_RAX, 0x77)

    def ret0(m, mu):
        from unicorn import x86_const as x86
        mu.reg_write(x86.UC_X86_REG_RAX, 0)
    ctx.imports({"user32.dll!CallWindowProcA": (call_window_proc, 0), "user32.dll!GetKeyState": (ret0, 0),
                 "winmm.dll!timeGetTime": (ret0, 0)})


def commands(w, names):
    """cmd_functions: one entry per name, in the order given."""
    head = 0
    for name in reversed(names):
        head = w.alloc(struct.pack("<QQQ", head, w.alloc(name.encode() + b"\0"), 0))
    w.ptr(CMD_FUNCTIONS, head)


def run(ctx, fn, args, con, extra=None, fakes=None, observe=None, ret="int"):
    base = dll_static("s_con")
    packed = con.pack()

    def setup(w):
        w.write(base, packed)
        w.write(0x148A8CD5C, struct.pack("<i", 0))  # Sys_Milliseconds not set up: P0024's timing stays out of it
        commands(w, ["map", "map_restart", "connect"])
        if extra:
            extra(w)
    CALLS.clear()
    r = ctx.m.call(fn, args, ret, setup, ctx.hooks(fakes or {}), ctx.hooks(observe or {}))
    assert not isinstance(r[0], str), r[0]
    return r, state(packed, r[2], base)


def key(ctx, msg, wparam, lparam, con, **kw):
    return run(ctx, ctx.enhanced("Con_WndProc"), [0x1234, msg, wparam, lparam], con, **kw)


def check_toggle_key(ctx):
    window_imports(ctx)
    r, s = key(ctx, WM_KEYDOWN, 0xC0, TOGGLE, Console())
    assert r[0] & 0xFF and s["open"] and s["eat"], "the toggle key doesn't open the console"
    r, s = key(ctx, WM_KEYDOWN, 0xC0, TOGGLE, Console(open=True))
    assert r[0] & 0xFF and not s["open"], "the toggle key doesn't close the console"
    r, s = key(ctx, WM_KEYDOWN, 0xC0, TOGGLE_REPEAT, Console(open=True))
    assert r[0] & 0xFF and s["open"], "an auto-repeat toggles"
    con = Console()
    con.eat = True
    r, s = key(ctx, WM_CHAR, ord("`"), TOGGLE, con)
    assert r[0] & 0xFF and not s["eat"] and s["input"] == "", "the toggle key's character isn't eaten"
    r, s = key(ctx, WM_KEYUP, 0xC0, TOGGLE | 3 << 30, Console())
    assert r[0] & 0xFF, "the toggle key's release reaches the game"
    r, s = key(ctx, WM_KEYDOWN, VK_ESCAPE, 1 << 16 | 1, Console(open=True))
    assert r[0] & 0xFF and not s["open"], "Escape doesn't close the console"


def check_messages_reach_the_game_unless_open(ctx):
    window_imports(ctx)
    wndproc = ctx.enhanced("IN_KeyTimeWndProc")
    cases = [  # (message, wParam, lParam, open, reaches the game)
        (WM_KEYDOWN, ord("W"), 0x11 << 16 | 1, False, True),
        (WM_KEYDOWN, ord("W"), 0x11 << 16 | 1, True, False),
        (WM_KEYUP, ord("W"), 0x11 << 16 | 3 << 30 | 1, True, True),
        (WM_CHAR, ord("w"), 0x11 << 16 | 1, False, True),
        (WM_CHAR, ord("w"), 0x11 << 16 | 1, True, False),
        (WM_SYSKEYDOWN, VK_RETURN, 0x1C << 16 | 1 << 29 | 1, True, True),
        (WM_LBUTTONDOWN, 1, 0, True, False),
        (WM_LBUTTONDOWN, 1, 0, False, True),
        (WM_KEYDOWN, 0xC0, TOGGLE, False, False),
    ]
    for msg, wp, lp, open_, reaches in cases:
        r, s = run(ctx, wndproc, [0x1234, msg, wp, lp], Console(open=open_), ret="int64")
        got = [c for c in CALLS if c[0] == "game"]
        assert bool(got) == reaches, f"message {msg:#x} (console {'open' if open_ else 'closed'}): " \
                                     f"{'reached' if got else 'did not reach'} the game"
        if reaches:
            assert got == [("game", msg)] and r[0] == 0x77, f"message {msg:#x}: not passed through unchanged"


def type_line(ctx, text, con):
    for ch in text:
        _, s = key(ctx, WM_CHAR, ord(ch), 0, con)
        con.text = s["input"]
    return con


def check_typing_and_history(ctx):
    window_imports(ctx)
    con = type_line(ctx, "cg_fov 80", Console(open=True))
    assert con.text == "cg_fov 80"
    _, s = key(ctx, WM_KEYDOWN, 0x08, 0, con)  # Backspace
    assert s["input"] == "cg_fov 8" and s["cursor"] == 8
    _, s = key(ctx, WM_KEYDOWN, VK_UP, 0, Console(open=True, history=["map mp_seatown", "cg_fov 80"]))
    assert s["input"] == "cg_fov 80", f"Up shows {s['input']!r}"


def dvar_fakes(ctx, found):
    """Dvar_FindMalleableVar's fake: a 0x60-byte int dvar `com_maxfps` (current 240, default 85) for that name."""
    cell = {}

    def extra(w):
        name = w.alloc(b"com_maxfps\0")
        cell["dvar"] = w.alloc(struct.pack("<QIBB2x", name, 1, 5, 0) + struct.pack("<i12x", 240) + bytes(16)
                               + struct.pack("<i12x", 85) + bytes(0x20))

    def find(mu):
        from unicorn import x86_const as x86
        name = ctx.m.read_cstr(mu.reg_read(x86.UC_X86_REG_RCX)).decode()
        CALLS.append(("find", name))
        return cell["dvar"] if found and name.lower() == "com_maxfps" else 0

    def add_text(mu):
        from unicorn import x86_const as x86
        CALLS.append(("cbuf", mu.reg_read(x86.UC_X86_REG_RCX), ctx.m.read_cstr(mu.reg_read(x86.UC_X86_REG_RDX)).decode()))
        return 0
    return extra, {"Dvar_FindMalleableVar": find, "Cbuf_AddText": add_text, "Dvar_ForEach": lambda mu: 0}, cell


def enter(ctx, text, found=True):
    extra, fakes, cell = dvar_fakes(ctx, found)
    _, s = key(ctx, WM_KEYDOWN, VK_RETURN, 0x1C << 16 | 1, Console(open=True, text=text), extra=extra, fakes=fakes)
    return s, [c for c in CALLS if c[0] == "cbuf"], cell


def check_enter_runs_the_line(ctx):
    window_imports(ctx)
    s, cbuf, _ = enter(ctx, "com_maxfps")
    assert not cbuf and s["input"] == "", "a setting's name alone goes to the command buffer"
    assert s["lines"][-2:] == [(1, "] com_maxfps"), (0, 'com_maxfps is "240"  (default "85")')], s["lines"]

    s, cbuf, cell = enter(ctx, "/com_maxfps 165")
    assert cbuf == [("cbuf", 0, "set com_maxfps 165\n")], cbuf
    assert s["lines"][-1] == (1, "] com_maxfps 165") and s["pending"] == cell["dvar"]

    s, cbuf, _ = enter(ctx, "map mp_seatown", found=False)
    assert cbuf == [("cbuf", 0, "map mp_seatown\n")] and s["lines"][-1] == (1, "] map mp_seatown"), (cbuf, s)

    s, cbuf, _ = enter(ctx, "noclip", found=False)
    assert cbuf == [("cbuf", 0, "noclip\n")], cbuf
    assert s["lines"][-1][0] == 2 and '"noclip"' in s["lines"][-1][1], s["lines"]

    s, cbuf, _ = enter(ctx, "   ")
    assert not cbuf and not s["lines"], "an empty line does something"


def check_tab_completes(ctx):
    window_imports(ctx)
    extra, fakes, _ = dvar_fakes(ctx, True)
    _, s = key(ctx, WM_KEYDOWN, VK_TAB, 0, Console(open=True, text="conn"), extra=extra, fakes=fakes)
    assert s["input"] == "connect " and not s["lines"], s
    _, s = key(ctx, WM_KEYDOWN, VK_TAB, 0, Console(open=True, text="ma"), extra=extra, fakes=fakes)
    assert s["input"] == "map", s["input"]
    assert s["lines"] == [(1, "ma"), (3, "  map"), (3, "  map_restart")], s["lines"]


def draw_setup(w, font_px=16):
    font = w.alloc(struct.pack("<Qi", 0, font_px) + bytes(0x20))
    w.ptr(CLS + 0x168, 0x5000)   # whiteMaterial (only passed along)
    w.ptr(CLS + 0x178, font)     # consoleFont
    w.u32(CLS + 0x188, 1920)
    w.u32(CLS + 0x18C, 1080)
    w.u32(CLS + 0x108, 1)


DRAW_FAKES = {"R_AddCmdDrawText": lambda mu: 0, "R_AddCmdDrawStretchPic": lambda mu: 0,
              "R_GetCharacterGlyph": lambda mu: 0}
DRAW_OBSERVE = {"R_AddCmdDrawText": "siqfffffqi", "R_AddCmdDrawStretchPic": "ffffffffqq"}


def check_drawn_only_while_open(ctx):
    window_imports(ctx)
    draw = ctx.enhanced("Con_DrawConsole")
    r, _ = run(ctx, draw, [0], Console(), extra=draw_setup, fakes=DRAW_FAKES, observe=DRAW_OBSERVE, ret="void")
    assert not r[3], f"drawn while closed: {r[3]}"
    r, _ = run(ctx, draw, [0], Console(open=True, text="cg_fov 90", lines=[(0, "hello")]), extra=draw_setup,
               fakes=DRAW_FAKES, observe=DRAW_OBSERVE, ret="void")
    names = test_mouse.by_name(ctx, r[3], DRAW_OBSERVE)
    texts = [c[1].decode() for c in names if c[0] == "R_AddCmdDrawText"]
    pics = [c for c in names if c[0] == "R_AddCmdDrawStretchPic"]
    assert "cg_fov 90" in texts and "hello" in texts, texts
    assert pics and all(c[10] == 0x5000 for c in pics), "not drawn with the white material"
    background = pics[0]
    w, h = (struct.unpack("<f", struct.pack("<I", v))[0] for v in background[3:5])
    assert w == 1920 and 0 < h <= 540, f"background {w} x {h}"
    fonts = {c[3] for c in names if c[0] == "R_AddCmdDrawText"}
    assert len(fonts) == 1 and 0 not in fonts, "not the console font"


def check_screen_hook(ctx):
    window_imports(ctx)
    hooks = ctx.recon.exports["iw5_call_hooks"]
    count = struct.unpack("<Q", bytes(ctx.m.mu.mem_read(hooks, 8)))[0]
    assert count == len(CALL_HOOKS)
    rva, target, original = struct.unpack("<QQ5s3x", bytes(ctx.m.mu.mem_read(hooks + 8 + CALL_HOOK_SIZE,
                                                                             CALL_HOOK_SIZE)))
    site = ctx.original("UI_RefreshFullscreen") - 0x2FC8A0 + 0xD489A
    assert rva == CALL_HOOKS[1].site and target == ctx.enhanced("Enhanced_UI_RefreshFullscreen")
    assert struct.unpack("<Bi", original) == (0xE8, ctx.original("UI_RefreshFullscreen") - (site + 5))
    observe = dict(DRAW_OBSERVE, UI_RefreshFullscreen="i", CG_DrawFPS="")
    r, _ = run(ctx, target, [0], Console(open=True, text="x"), extra=draw_setup,
               fakes=dict(DRAW_FAKES, UI_RefreshFullscreen=lambda mu: 0, CG_DrawFPS=lambda mu: 0), observe=observe,
               ret="void")
    names = [c[0] for c in test_mouse.by_name(ctx, r[3], observe)]
    assert names[:2] == ["UI_RefreshFullscreen", "CG_DrawFPS"] and names.count("UI_RefreshFullscreen") == 1, names
    assert "R_AddCmdDrawText" in names[1:], "the console isn't drawn after the menus"


def check_no_mouse_look_while_open(ctx):
    fk, ob = frame_hooks(ctx)
    base = dll_static("s_con")
    seen = 0
    for i, inp in enumerate(tw.frame_inputs()[:200]):
        test_mouse.RAW["dx"], test_mouse.RAW["dy"] = 37, -11

        def setup(w, f=inp["setup"]):
            f(w)
            w.u8(base, 1)
        r = ctx.m.call(ctx.enhanced("IN_Frame"), [], "void", setup, fk, ob)
        assert not isinstance(r[0], str), f"input {i}: {r[0]}"
        for c in test_mouse.by_name(ctx, r[3], test_mouse.OBSERVED_IN_FRAME):
            if c[0] == "CL_MouseEvent":
                seen += 1
                assert c[3:5] == (0, 0), f"input {i}: the view turns by {c[3:5]} while the console is open"
    assert seen, "no mouse events"


CHECKS = [check_toggle_key, check_messages_reach_the_game_unless_open, check_typing_and_history,
          check_enter_runs_the_line, check_tab_completes, check_drawn_only_while_open, check_screen_hook,
          check_no_mouse_look_while_open]
