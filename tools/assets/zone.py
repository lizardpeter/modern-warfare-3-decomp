#!/usr/bin/env python3
"""Reader for the start of an IW5 Store zone (the data inside a fastfile): the XFile header, the XAssetList, its
script strings and the asset entries. docs/assets/zones.md has the layout and where each rule comes from.

The Store build is x64 and so are its zones: pointers take 8 bytes. A pointer the loader fills from the stream is
stored as 0xFFFFFFFFFFFFFFFF (inline: the data follows) or 0xFFFFFFFFFFFFFFFE (inline, and recorded for later
references); 0 is null; any other value refers to data already loaded, as (block << 28 | offset) + 1
(DB_ConvertOffsetToPointer). An asset entry's header can be such a reference.

Usage:  zone.py ZONE.ff     prints the header counts and the number of assets of each type
"""
import collections
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import fastfile  # noqa: E402

# g_assetNames (Store MP 140552380, 46 entries): XAssetType order.
ASSET_TYPES = [
    "physpreset", "phys_collmap", "xanim", "xmodelsurfs", "xmodel", "material", "pixelshader", "vertexshader",
    "vertexdecl", "techset", "image", "sound", "sndcurve", "loaded_sound", "col_map_mp", "com_map", "glass_map",
    "aipaths", "vehicle_track", "map_ents", "fx_map", "gfx_map", "lightdef", "ui_map", "font", "menufile", "menu",
    "localize", "attachment", "weapon", "snddriverglobals", "fx", "impactfx", "surfacefx", "aitype", "mptype",
    "character", "xmodelalias", "rawfile", "scriptfile", "stringtable", "leaderboarddef", "structureddatadef",
    "tracer", "vehicle", "addon_map_ents",
]
PTR_INLINE = 0xFFFFFFFFFFFFFFFF
PTR_INLINE_SHARED = 0xFFFFFFFFFFFFFFFE
XASSETLIST = struct.Struct("<I4xQI4xQ")  # stringList {count, strings}, assetCount, assets: 0x20 (DB_LoadXFile reads 0x20)
XASSET = struct.Struct("<I4xQ")           # type, header


class ZoneError(ValueError):
    pass


def _strings(data: bytes, pos: int, count: int, pointer: int) -> tuple[list[str | None], int]:
    if pointer == 0:
        return [], pos
    if pointer not in (PTR_INLINE, PTR_INLINE_SHARED):
        raise ZoneError(f"string array pointer {pointer:#x} is not inline")
    pointers = struct.unpack_from(f"<{count}Q", data, pos)
    pos += 8 * count
    out = []
    for p in pointers:
        if p in (PTR_INLINE, PTR_INLINE_SHARED):
            end = data.index(b"\0", pos)
            out.append(data[pos:end].decode("latin-1"))
            pos = end + 1
        elif p == 0:
            out.append(None)
        else:
            raise ZoneError(f"string pointer {p:#x} is not inline")
    return out, pos


def read_asset_list(data: bytes) -> dict:
    """Parse the XAssetList that follows the XFile header in zone data from fastfile.read_zone."""
    pos = fastfile.XFILE_SIZE
    string_count, strings, asset_count, assets = XASSETLIST.unpack_from(data, pos)
    pos += XASSETLIST.size
    script_strings, pos = _strings(data, pos, string_count, strings)
    if assets not in (PTR_INLINE, PTR_INLINE_SHARED):
        raise ZoneError(f"asset array pointer {assets:#x} is not inline")
    # no padding in the file: DB_AllocStreamPos (140111070) aligns the position in the block, not the file
    entries = []
    for i in range(asset_count):
        kind, header = XASSET.unpack_from(data, pos + XASSET.size * i)
        # the header pointer is checked by the type's loader (Load_XAssetHeader); code_post_gfx_mp's snddriverglobals
        # entry holds a raw build-time address (0x1825FA320), so only the type is checked here
        if kind >= len(ASSET_TYPES):
            raise ZoneError(f"asset {i} at {pos + XASSET.size * i:#x}: type {kind}, header {header:#x}")
        entries.append((ASSET_TYPES[kind], header))
    pos += XASSET.size * asset_count
    return {"scriptStrings": script_strings, "assets": entries, "assetsEnd": pos}


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    with open(argv[1], "rb") as f:
        _, data = fastfile.read_zone(f.read())
    zone = read_asset_list(data)
    counts = collections.Counter(kind for kind, _ in zone["assets"])
    print(f"{argv[1]}: {len(zone['scriptStrings'])} script strings, {len(zone['assets'])} assets")
    for kind, n in counts.most_common():
        print(f"  {n:6d}  {kind}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
