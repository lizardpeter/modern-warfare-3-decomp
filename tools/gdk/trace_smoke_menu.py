"""Observe the pinned Store multiplayer menu in GDB during the Wine smoke run."""
import os
from pathlib import Path
import time

import gdb


PHASE = Path(os.environ["IW5_SMOKE_PHASE"])
IMAGE_BASE = 0x140000000
SIGNIN_DISPATCH_RETURN = 0x14025F478
pending_signin = set()


def register(name):
    return int(gdb.selected_frame().read_register(name))


def memory(address, length):
    return bytes(gdb.selected_inferior().read_memory(address, length))


def pointer(address):
    return int.from_bytes(memory(address, 8), "little")


def connection_state():
    return int.from_bytes(memory(0x1448DA8F4, 4), "little")


def string(address):
    if not address:
        return ""
    # Read within one page at a time. Cap log output for long menu scripts.
    data = b""
    while len(data) < 192:
        chunk = memory(address, min(192 - len(data), 4096 - address % 4096))
        head, end, _ = chunk.partition(b"\0")
        data += head
        if end:
            break
        address += len(chunk)
    return data.decode("ascii", "backslashreplace")


def window_input():
    message = register("edx")
    key = register("r8d")
    if message in (0x201, 0x202) or (message in (0x100, 0x101) and key == 13):
        return f"wndproc msg={message:#x} wparam={key:#x} lparam={register('r9d'):#x}"


def engine_key(key_reg, down_reg, layer):
    key = register(key_reg)
    if key in (13, 200):
        return f"{layer} key={key} down={register(down_reg)}"


def menu_action():
    item, script = register("rdx"), register("r8")
    if item and script and pointer(item + 0x128) == script:
        return f"item_action name={string(pointer(item))!r}"


def ui_script():
    return f"ui_script args={string(pointer(register('rdx')))!r}"


def event_handler():
    item = register("r15")
    handler = register("rbx")
    index, kind = register("r14d"), register("r8d")
    payload = pointer(handler)
    name = string(pointer(item)) if item else ""
    detail = f" text={string(payload)!r}" if kind == 0 else ""
    return f"event_handler item={name!r} index={index} type={kind} data={payload:#x}{detail}"


def event_condition():
    item, handler = register("r15"), register("rbx")
    expression = pointer(pointer(handler) + 8)
    return (f"event_condition item={string(pointer(item))!r} index={register('r14d')} "
            f"expression={expression:#x} result={register('al')} entries={statement(expression)}")


def statement(expression):
    """Statement_s (x64): numEntries, then expressionEntry[24 bytes]: type (0 operator: operationEnum at +8,
    1 operand: dataType at +8, value at +0x10). Operators from 0x1B (OP_TOINT) index the name table at 1405699C8."""
    if not expression:
        return "-"
    count = int.from_bytes(memory(expression, 4), "little")
    entries = pointer(expression + 8)
    out = []
    for i in range(min(count, 24)):
        e = entries + 24 * i
        kind = int.from_bytes(memory(e, 4), "little")
        value = int.from_bytes(memory(e + 8, 4), "little")
        if kind == 0:
            name = string(pointer(0x1405699C8 + 8 * (value - 0x1B))) if 0x1B <= value < 0x1B + 327 else ""
            out.append(f"op{value:#x}{('=' + name) if name else ''}")
        else:
            data = int.from_bytes(memory(e + 0x10, 8), "little")
            out.append(f"val{value}:{string(data) if value == 2 else hex(data)}")
    return f"{count}[{' '.join(out)}]"


def queued_command():
    return f"queued_command text={string(register('rdx'))!r}"


def signin():
    # Cmd_ExecuteSingleCommand calls xsignin, which tail-jumps to the sign-in wrapper.
    if pointer(register("rsp")) == SIGNIN_DISPATCH_RETURN:
        pending_signin.add(gdb.selected_thread().global_num)
    return f"xsignin entered connection_state={connection_state()}"


def signin_return():
    thread = gdb.selected_thread().global_num
    if thread in pending_signin:
        pending_signin.remove(thread)
        return f"xsignin return={register('al'):#x} connection_state={connection_state()}"


def signin_submission():
    controller = register("ecx")
    if controller == 0:
        user_state = int.from_bytes(memory(0x143D60C38, 4), "little")
        return f"signin_submission controller=0 user_state={user_state}"
    return f"signin_submission controller={controller}"


def open_menu():
    return f"open_menu name={string(register('rdx'))!r} function={register('pc'):#x}"


def online_flags():
    return f"online_flags mask={register('eax'):#x} caller={pointer(register('rsp') + 0x28):#x}"


def wait_result(name, reg):
    """A result inside the online connection wait (1402202B0), as the next instruction tests it."""
    return lambda: f"wait {name}={register(reg):#x}"


def log(phase, event):
    gdb.write(f"IW5_MENU_TRACE {time.time():.3f} {phase} {event}\n")
    gdb.flush()


class Probe(gdb.Breakpoint):
    def __init__(self, address, observe):
        super().__init__(f"*{address:#x}", internal=True)
        self.observe = observe
        self.seen = set()

    def stop(self):
        phase = PHASE.read_text().strip()
        if not phase:
            return False
        try:
            event = self.observe()
        except (gdb.error, OverflowError) as exc:
            event = f"read_error {self.location}: {exc}"
        key = (phase, event)
        if event and key not in self.seen and len(self.seen) < 128:
            self.seen.add(key)
            log(phase, event)
        return False


def main():
    pid = gdb.selected_inferior().pid
    maps = Path(f"/proc/{pid}/maps").read_text().splitlines()
    if not any(line.startswith(f"{IMAGE_BASE:x}-") and line.endswith("/iw5mp_ship.exe") for line in maps):
        raise gdb.GdbError("Store executable is missing from the expected image base")
    # Original x64 window procedure, client/UI key dispatch, the item's action
    # script call, the UI script interpreter, named menu opens, and the
    # Live_SyncOnlineDataFlags epilogue after EAX receives the result.
    probes = (
        (0x14033EBF0, window_input),
        (0x1400AE7C0, lambda: engine_key("edx", "r8d", "client_key")),
        (0x1402ECD50, lambda: engine_key("r8d", "r9d", "menu_key")),
        (0x1402ED3D1, menu_action),
        (0x1402E5ED9, event_handler),
        (0x1402E5FF1, event_condition),
        (0x1402FDF30, ui_script),
        (0x1402EF940, open_menu),
        (0x1402EF9C0, open_menu),
        (0x14025E800, queued_command),
        (0x1400CEC30, signin),
        (0x1403390D0, signin_submission),
        (SIGNIN_DISPATCH_RETURN, signin_return),
        (0x140220D72, online_flags),
        # 1402202B0, the wait PLAY's connection request goes through: its gates, the online readiness check
        # (140338740: 0 is ready), the pending-transfer check (14027D960) and the log-on status
        (0x1402202B9, wait_result("all_local_clients_disconnected", "al")),
        (0x1402202CF, wait_result("menu_level", "al")),
        (0x1402202DF, wait_result("not_menu_level_check", "eax")),
        (0x14022036D, wait_result("readiness_after_1500ms", "eax")),
        (0x140220376, wait_result("transfer_pending", "al")),
        (0x1402203AF, wait_result("readiness", "eax")),
        (0x1402203C2, wait_result("logon_status", "eax")),
        (0x1402203D1, wait_result("lobby_status", "eax")),
        # the player setup's last steps: the active profile from the gamertag (1401A6020), set (140270570), its
        # stats marked loaded (1400B17B0: what isprofilesignedin's 1400B1770 reads)
        (0x1401A6020, lambda: "player_profile_setup"),
        (0x140270570, lambda: f"set_profile name={string(register('rdx'))!r}"),
        (0x1400B17B0, lambda: "profile_stats_loaded"),
    )
    for address, observe in probes:
        Probe(address, observe)
    gdb.write("IW5_MENU_TRACE attached\n")
    gdb.flush()
    PHASE.with_name("menu-trace-ready").touch()


main()
