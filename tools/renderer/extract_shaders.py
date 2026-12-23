#!/usr/bin/env python3
"""Extract the Direct3D 9 shader bytecode the fast files carry, each distinct program once, for the shader converter
and its tests (docs/shaders.md).

    python3 tools/renderer/extract_shaders.py [--install FOLDER_OR_URL] [--out build/shaders]
                                              [--all | zone ...]

Zones come from an install folder or from the R2 copy, where only the zones asked for are fetched (kept in memory,
never written). With no names, the zones with the start-up shaders and one map (DEFAULT_ZONES); --all takes every
multiplayer zone. Writes shaders.bin, a sequence of {u32 size in bytes, u32 zones that hold it, the bytecode}, and
prints how many programs each zone holds. The output is game data: it stays under build/, never in git.

A program is found by its own structure rather than through the asset loaders: a version token, instructions whose
length tokens (or, before shader model 2, nothing) chain exactly to an end token. A zone's loader writes the bytecode
inline and unmodified (Load_CreateMaterialPixelShader hands it to CreatePixelShader), so a complete chain is a program;
tests/vulkan converts every one, so a false hit would show up as a failure there.
"""
import argparse
import hashlib
import re
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools" / "assets"))
import fastfile  # noqa: E402
from trim_install import Source  # noqa: E402

DEFAULT_INSTALL = "https://r2.houseofkublai.com/mw3/DUMP"
DEFAULT_ZONES = ["code_pre_gfx_mp", "code_post_gfx_mp", "ui_mp", "common_mp", "patch_mp", "mp_seatown"]
MAPS = ["mp_alpha", "mp_bootleg", "mp_bravo", "mp_carbon", "mp_dome", "mp_exchange", "mp_hardhat", "mp_interchange",
        "mp_lambeth", "mp_mogadishu", "mp_paris", "mp_plaza2", "mp_radar", "mp_seatown", "mp_underground",
        "mp_village"]
ALL_ZONES = ["code_pre_gfx_mp", "localized_code_pre_gfx_mp", "code_post_gfx_mp", "localized_code_post_gfx_mp", "ui_mp",
             "localized_ui_mp", "common_mp", "localized_common_mp", "patch_mp", "dlc1_ui_mp", "dlc2_ui_mp",
             *MAPS, *(m + "_load" for m in MAPS)]

# a vertex or pixel shader's version token, 1.0 to 3.x; the minor is a revision (ps_2_x is 2.1)
VERSION = re.compile(rb"[\x00-\x04\xff][\x01-\x03][\xfe\xff]\xff", re.S)
END = 0x0000FFFF
COMMENT = 0xFFFE


def program_at(data, start):
    """The bytecode that starts at `start`, or None when the tokens there don't chain to an end token."""
    version, = struct.unpack_from("<I", data, start)
    if (version >> 8 & 0xFF) < 2:
        return None  # shader model 1 has no length tokens, and the game has none (docs/shaders.md)
    pos, last, real = start + 4, len(data) - 4, False
    while pos <= last:
        token, = struct.unpack_from("<I", data, pos)
        pos += 4
        if token == END:
            return data[start:pos] if real else None
        opcode = token & 0xFFFF
        if opcode == COMMENT:
            pos += 4 * (token >> 16 & 0x7FFF)
            continue
        if opcode > 0x60 or token >> 31:
            return None
        pos += 4 * (token >> 24 & 0xF)
        real |= opcode != 0  # zeroed data after a chance version token reads as nops
    return None


def programs(data):
    at = 0
    while match := VERSION.search(data, at):
        code = program_at(data, match.start())
        if code:
            yield code
            at = match.start() + len(code)
        else:
            at = match.start() + 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--install", default=DEFAULT_INSTALL)
    ap.add_argument("--out", type=Path, default=ROOT / "build" / "shaders")
    ap.add_argument("--all", action="store_true")
    ap.add_argument("zones", nargs="*")
    args = ap.parse_args()
    source = Source(args.install)
    names = ALL_ZONES if args.all else args.zones or DEFAULT_ZONES
    found, total = {}, 0
    for name in names:
        try:
            raw = source.read(f"zone/english/{name}.ff")
        except (RuntimeError, OSError) as e:
            sys.exit(f"{name}: {e}")
        _, data = fastfile.read_zone(raw, name)
        here = [0, 0]
        tables = data.count(b"CTAB")
        new = 0
        seen = set()
        for code in programs(data):
            here[code[2] == 0xFF] += 1  # FFFE: vertex, FFFF: pixel
            key = hashlib.sha256(code).digest()
            if key in seen:
                continue
            seen.add(key)
            if key in found:
                found[key][1] += 1
            else:
                found[key] = [code, 1]
                new += 1
        total += sum(here)
        if sum(here) != tables:  # every one the game has carries its constant table
            sys.exit(f"{name}: {sum(here)} programs found but {tables} constant tables")
        print(f"{name}: {here[0]} vertex and {here[1]} pixel shaders, {new} not seen before", flush=True)
    args.out.mkdir(parents=True, exist_ok=True)
    with open(args.out / "shaders.bin", "wb") as f:
        for code, zones in sorted(found.values()):
            f.write(struct.pack("<II", len(code), zones) + code)
    vertex = sum(1 for code, _ in found.values() if code[2] == 0xFE)
    print(f"{args.out / 'shaders.bin'}: {len(found)} distinct programs ({vertex} vertex, {len(found) - vertex} "
          f"pixel) of {total} in {len(names)} zones")


if __name__ == "__main__":
    main()
