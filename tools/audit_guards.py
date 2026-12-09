"""The shipped enhanced DLL keeps the game off official services: every guard is in it, unchanged.

Each guard below is a function of the Store exe the enhanced build must replace, and the replacement it must be
replaced with; without one, that path reaches a publisher or platform service again. tools/build_runtime.py runs
this on the DLL it builds (so CI fails before anything ships), with:
- every guard present in the redirect table, at its address, to its named replacement (one missing, moved or
  pointing elsewhere fails);
- no direct or delay import of an HTTP or platform network client in the DLL (WinHTTP, WinINet, XCurl, the GDK
  runtimes: tools/gdk/audit_isolation.py has those), so a guard can't be bypassed from the DLL itself.
Winsock stays allowed: the local DemonWare listens on loopback (docs/online.md).

Not covered, and why: MSPing (14033A170) is still the original, sending ICMP echo only when a ping dvar asks for it
(off by default; docs/online.md). Each added guard goes in GUARDS with its patch.
"""
import sys

# exe VA -> (the replacement's scoped name, the patch, what the original would reach)
GUARDS = {
    0x1403D81D0: ("Initialize@CurlProvider@httpclient@xbox", "P0004", "libHttpClient's XCurl provider"),
    0x1403D83C0: ("PerformAsync@CurlProvider@httpclient@xbox", "P0004", "libHttpClient HTTP requests (Xbox services)"),
    0x1404148F0: ("BdGetHostByName", "P0006", "DemonWare host lookups"),
    0x140414D00: ("BdSendTo", "P0007", "DemonWare UDP"),
    0x140449870: ("BdConnectStream", "P0007", "DemonWare TCP (the lobby, auth, storage)"),
    0x1403E9FE0: ("BdBeginWinHttpRequest", "P0007", "DemonWare HTTP"),
    0x1403DF670: ("WinHttpInitializeRequest", "P0007", "the publisher's WinHTTP downloads"),
    0x140410970: ("BdInitNetStartParams", "P0015", "DemonWare's address discovery"),
    0x1403601E0: ("XGameRuntimeLoadModule", "P0003", "the GDK runtime (Xbox Live, Store, sign-in)"),
}
# the call hooks that must stay (exe VA of the call -> the hook)
CALL_HOOK_GUARDS = {
    0x14033BD9E: ("Enhanced_ComInit", "P0014", "the local services started before the engine"),
}
BLOCKED_MODULES = ("winhttp.dll", "wininet.dll", "xcurl.dll", "urlmon.dll", "webio.dll")


def audit(lines, modules):
    """lines: build_runtime's "VA -> name" for every redirect and call hook; modules: the DLL's imported modules.
    Returns the problems (empty: the DLL passes)."""
    present = {}
    for line in lines:
        va, name = line.split(" -> ")
        present.setdefault(int(va, 16), []).append(name)
    problems = []
    for table in (GUARDS, CALL_HOOK_GUARDS):
        for va, (name, patch, what) in sorted(table.items()):
            got = present.get(va)
            if not got:
                problems.append(f"{va:X} ({patch}): not replaced, {what} would be reached")
            elif got != [name]:
                problems.append(f"{va:X} ({patch}): replaced by {', '.join(got)}, expected {name}")
    for module in sorted(modules):
        if module.lower() in BLOCKED_MODULES:
            problems.append(f"the DLL imports {module}")
    return problems


def check(lines, modules, label):
    problems = audit(lines, modules)
    if problems:
        raise AssertionError(f"{label}: service guards missing:\n  " + "\n  ".join(problems))
    return f"{label}: all {len(GUARDS) + len(CALL_HOOK_GUARDS)} service guards present, no HTTP client imports"


if __name__ == "__main__":
    sys.exit("run through tools/build_runtime.py")
