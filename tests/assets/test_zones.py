#!/usr/bin/env python3
"""The Store exe's own loaders (tests/assets/zone_emu.py) read each zone to exactly its end and fill every block to
exactly the size its XFile gives (the temp block to 0x20 less: docs/assets/zones.md 3).

    python3 tests/assets/test_zones.py <iw5mp_ship.exe or iw5sp_ship.exe> <zone dir> [zone ...]

The exe decides the build (its SHA-256 in target.toml), and the build how zones are read: multiplayer's signed
zones, single player's unsigned ones (docs/assets/single-player.md). Zones are read from <zone dir>/<name>.ff,
downloaded from R2 (`mw3/DUMP/zone/english/`) when missing. A signed zone needs no pin: every 0x2000-byte piece is
checked against the SHA-256 chain in its signed header (tools/assets/fastfile.py). An unsigned one has no such chain,
so the single-player zones CI reads are pinned here (SP_PINS). With no names, the zones CI checks (DEFAULT).
"""
import sys
import tomllib
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools" / "assets"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(ROOT / "tools" / "assets" / "loaders"))
import fastfile  # noqa: E402
import stand_ins  # noqa: E402
import zone_emu  # noqa: E402

# every asset type the MP zones hold, in under a minute
DEFAULT = ["code_pre_gfx_mp", "code_post_gfx_mp", "ui_mp", "patch_mp", "mp_seatown"]
# single player's startup zones, a level (berlin: its world, AI paths and vehicle track) and a Special Ops mission
SP_PINS = {
    "code_pre_gfx": "ba96325369d8ada728359f1f5f24426e086c77889eb7d6d5b9958b71a35fd778",
    "code_post_gfx": "05ddd7d29f5ec12ce20036649d1602641c4149bea36566a023176ce4f2222428",
    "ui": "14f3aa5b8a2d2bdd47a8230e48de9447362b6b5e8a86bc7617fee6187c9ff283",
    "common": "295cada377c5217db3d967cde3239375d61f3c81d48ed6ffabf0e6777f225792",
    "patch": "876c49d10599594df7eeba429eda60cf349c464b12a232c84a31dec8c671b45e",
    "sp_intro": "3115985869272f251deb35fee1e801de2839527e2b33f3b35bd43470dcdaec9b",
    "sp_payback": "7a92ba54c12d72fcf3d699efa79c0866c2c8e1dda831482980be06d25961b217",
    "so_ied_berlin": "4325e6fd5f8292be9f2647308016147ba08196734f29c09bee51c1cac9c00c15",
    "berlin": "69fbafe725bcf9b29c435a55237479c00bb48c7fe6d12a39998868412b7c1a14",
}
DEFAULT_SP = ["code_pre_gfx", "code_post_gfx", "ui", "patch", "sp_intro", "so_ied_berlin", "berlin"]


def build_of(exe):
    """The build of an exe file (target.toml SHA-256)."""
    return stand_ins.build_of(Path(exe).read_bytes())


def read(name, folder, build):
    """The zone's data as `build` reads it; a single-player zone must match its pin."""
    raw = fetch(name, folder).read_bytes()
    if build == "iw5sp_ship":
        import hashlib
        pin = SP_PINS.get(name)
        if not pin or hashlib.sha256(raw).hexdigest() != pin:
            raise SystemExit(f"{name}: not a pinned single-player zone (SP_PINS)")
    return fastfile.read_zone(raw, name, build)[1]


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
    exe, folder = sys.argv[1], sys.argv[2]
    build = stand_ins.build_of(Path(exe).read_bytes())
    names = sys.argv[3:] or (DEFAULT_SP if build == "iw5sp_ship" else DEFAULT)
    bad = 0
    for name in names:
        data = read(name, folder, build)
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
