#!/usr/bin/env python3
"""The Store exe's own loaders (tests/assets/zone_emu.py) read each zone to exactly its end and fill every block to
exactly the size its XFile gives (the temp block to 0x20 less: docs/assets/zones.md 3).

    python3 tests/assets/test_zones.py <iw5mp_ship.exe> <zone dir> [zone ...]

Zones are read from <zone dir>/<name>.ff, downloaded from R2 (`mw3/DUMP/zone/english/`) when missing. A downloaded
zone needs no pin: every 0x2000-byte piece is checked against the SHA-256 chain in its signed header
(tools/assets/fastfile.py). With no names, the zones CI checks (DEFAULT).
"""
import sys
import tomllib
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "assets"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import fastfile  # noqa: E402
import zone_emu  # noqa: E402

# every asset type the MP zones hold, in under a minute
DEFAULT = ["code_pre_gfx_mp", "code_post_gfx_mp", "ui_mp", "patch_mp", "mp_seatown"]


def fetch(name, folder):
    path = Path(folder) / f"{name}.ff"
    if not path.exists():
        base = tomllib.loads((ROOT / "target.toml").read_text())["r2_public"]
        path.parent.mkdir(parents=True, exist_ok=True)
        req = urllib.request.Request(f"{base}mw3/DUMP/zone/english/{name}.ff",
                                     headers={"User-Agent": "modern-warfare-3-decomp/test"})
        with urllib.request.urlopen(req) as r, open(path, "wb") as f:
            while chunk := r.read(1 << 20):
                f.write(chunk)
    return path


def main():
    exe, folder, names = sys.argv[1], sys.argv[2], sys.argv[3:] or DEFAULT
    bad = 0
    for name in names:
        _, data = fastfile.read_zone(fetch(name, folder).read_bytes(), name)
        emu = zone_emu.ZoneEmu(exe, data)
        emu.load()
        sizes = [s for _, s in emu.blocks]
        expect = [max(0, sizes[0] - zone_emu.XASSETLIST_SIZE)] + sizes[1:]
        used = emu.blocks_used()
        ok = emu.pos == len(data) and used == expect
        bad += not ok
        print(f"{'ok  ' if ok else 'FAIL'} {name}: {len(emu.assets)} assets linked, read {emu.pos:#x} of "
              f"{len(data):#x}, blocks used {used} of {sizes}")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
