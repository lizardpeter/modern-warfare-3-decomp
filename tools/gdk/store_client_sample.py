#!/usr/bin/env python3
"""Sample the pinned Store client's match state during the isolated Wine smoke run."""
import os
import struct
import sys
from pathlib import Path

# iw5mp_ship 2.0.3.0, confirmed by CL_InitCGame, CL_FirstSnapshot and CL_SetCGameTime.
IMAGE_BASE = 0x140000000
CONNECTION_STATE = 0x140E1EBEC
SNAPSHOT_SERVER_TIME = 0x140E2208C
MAP_NAME = 0x140E22144
# dwLogOnUpdate and the Store license accessor used by Live_SyncOnlineDataFlags.
DEMONWARE_STATE = 0x141901020
STORE_LICENSE = 0x143D60288
# What the PLAY button's wait (1402202B0 through 140338740) needs: the online connection request (s_connectionState,
# 1 requested, 2 waiting), bdNet's start state (140257AB0: 3/5 starting, 4/6 started) and the network-connected flag
# the connectivity hint callback sets (1403EA350).
SIGNIN_CONNECTION = 0x1448DA8F4
BDNET_STATE = 0x14056130C
NETWORK_CONNECTED = 0x14A706B22


def main():
    process = Path("/proc") / str(int(sys.argv[1]))
    mappings = (process / "maps").read_text().splitlines()
    if not any(line.startswith(f"{IMAGE_BASE:x}-") and line.endswith("/iw5mp_ship.exe")
               for line in mappings):
        raise SystemExit("Wine has no Store executable mapping at the pinned image base")
    with (process / "mem").open("rb", buffering=0) as memory:
        state = struct.unpack("<I", os.pread(memory.fileno(), 4, CONNECTION_STATE))[0]
        server_time = struct.unpack("<i", os.pread(memory.fileno(), 4, SNAPSHOT_SERVER_TIME))[0]
        map_name = os.pread(memory.fileno(), 64, MAP_NAME).partition(b"\0")[0].decode("ascii", "replace")
        demonware = struct.unpack("<I", os.pread(memory.fileno(), 4, DEMONWARE_STATE))[0]
        store_license = os.pread(memory.fileno(), 1, STORE_LICENSE)[0]
        signin = struct.unpack("<I", os.pread(memory.fileno(), 4, SIGNIN_CONNECTION))[0]
        bdnet = struct.unpack("<I", os.pread(memory.fileno(), 4, BDNET_STATE))[0]
        network = os.pread(memory.fileno(), 1, NETWORK_CONNECTED)[0]
    print(f"state={state} snapshot={server_time} map={map_name}")
    print(f"demonware_state={demonware} store_license={store_license}")
    print(f"online_connection={signin} bdnet_state={bdnet} network_connected={network}")


if __name__ == "__main__":
    main()
