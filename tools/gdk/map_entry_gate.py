#!/usr/bin/env python3
"""Fail closed unless original engine logs show client init and its active action.
A successful check establishes client activation, not rendering or input quality.
The active-action convention is from the Xbox reference and must be confirmed on Store.
"""
import re
import sys
from pathlib import Path

def active(text):
    init=re.search(r"(?m)^.*CL_InitCGame:\s*[0-9.]+\s+seconds\s*$",text)
    if not init:
        return False
    return bool(re.search(r"(?m)^\s*IW5_CI_ACTIVE\s*$",text[init.end():]))

def advancing_snapshots(text):
    times = {}
    # the map as the client keeps it: "mp_dome", or its BSP path, "maps/mp/mp_dome.d3dbsp"
    for snapshot, level in re.findall(r"(?m)^state=9 snapshot=(\d+) map=(?:maps/mp/)?(mp_[a-z0-9_]+)(?:\.d3dbsp)?$",
                                      text):
        current = int(snapshot)
        if level in times and current > times[level]:
            return True
        times[level] = current
    return False

def main():
    root=Path(sys.argv[1])
    store = root / "store-client-state.txt"
    if store.is_file() and advancing_snapshots(store.read_text(encoding="utf-8")):
        print("CLIENT ACTIVE: Store client received advancing snapshots on a multiplayer map")
        return 0
    files=sorted(root.glob("engine-console-*.log"))
    for f in files:
        if active(f.read_text(encoding="utf-8",errors="replace")):
            print(f"CLIENT ACTIVE: {f.name}; review screenshot/input before claiming playable")
            return 0
    print("MAP ENTRY NOT VERIFIED: no ordered client initialization and active-action evidence")
    print("Engine logs found:",len(files))
    return 1

if __name__=="__main__":
    sys.exit(main())
