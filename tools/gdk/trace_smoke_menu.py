"""Observe the pinned Store multiplayer menu in GDB during the Wine smoke run."""
import os
from pathlib import Path
import time

import gdb


PHASE = Path(os.environ["IW5_SMOKE_PHASE"])
IMAGE_BASE = 0x140000000


def register(name):
    return int(gdb.selected_frame().read_register(name))


def memory(address, length):
    return bytes(gdb.selected_inferior().read_memory(address, length))


def pointer(address):
    return int.from_bytes(memory(address, 8), "little")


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
            f"expression={expression:#x} result={register('al')}")


def queued_command():
    return f"queued_command text={string(register('rdx'))!r}"


def open_menu():
    return f"open_menu name={string(register('rdx'))!r} function={register('pc'):#x}"


def online_flags():
    return f"online_flags mask={register('eax'):#x} caller={pointer(register('rsp') + 0x28):#x}"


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
            gdb.write(f"IW5_MENU_TRACE {time.time():.3f} {phase} {event}\n")
            gdb.flush()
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
        (0x140220D72, online_flags),
    )
    for address, observe in probes:
        Probe(address, observe)
    gdb.write("IW5_MENU_TRACE attached\n")
    gdb.flush()


main()
