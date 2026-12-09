"""tools/audit_guards.py on made-up builds: complete passes; each guard missing, misdirected or doubled fails, and
so does an HTTP client import."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from audit_guards import CALL_HOOK_GUARDS, GUARDS, audit  # noqa: E402

COMPLETE = [f"{va:X} -> {name}" for va, (name, _, _) in {**GUARDS, **CALL_HOOK_GUARDS}.items()]
OTHER = ["140336CD0 -> IN_Frame", "1400D489A -> Enhanced_UI_RefreshFullscreen"]
MODULES = ["kernel32.dll", "user32.dll", "ws2_32.dll"]

assert audit(COMPLETE + OTHER, MODULES) == []
for i, line in enumerate(COMPLETE):
    without = COMPLETE[:i] + COMPLETE[i + 1:]
    problems = audit(without + OTHER, MODULES)
    assert len(problems) == 1 and "not replaced" in problems[0], (line, problems)
    va = line.split(" -> ")[0]
    wrong = without + [f"{va} -> SomethingElse"]
    assert "expected" in audit(wrong, MODULES)[0], line
    doubled = COMPLETE + [f"{va} -> SomethingElse"]
    assert len(audit(doubled, MODULES)) == 1, line
for module in ("winhttp.dll", "WININET.dll", "xcurl.dll"):
    assert audit(COMPLETE, MODULES + [module]) == [f"the DLL imports {module}"], module
print(f"audit_guards: {len(COMPLETE)} guards, every removal and misdirection caught")
