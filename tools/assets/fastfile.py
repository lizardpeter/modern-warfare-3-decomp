#!/usr/bin/env python3
"""Reader for IW5 Store fastfile containers: the header, the signed block structure and the zone data it holds.

docs/assets/zones.md has the format and the Store code each rule comes from. In short:

  0x00  magic    b"IWff0100" (the Store also accepts b"IWffu100" here, then refuses it: "file not supported")
  0x08  u32      version: 1
  0x0C  u8       allowOnlineUpdate
  0x0D  u64      FILETIME the zone was built
  0x15  0x2000   signed header block, b"IWffs100": SHA-256 of its own tail, RSA-2048 signature over that hash,
                 the zone name, and one SHA-256 per hash block
  then  groups   a 0x2000 hash block (256 SHA-256s, checked against the header's list), then up to 256 data pieces
                 of 0x2000 bytes, each checked against its hash

The data pieces, concatenated, are one zlib stream; inflated, it is the zone: an XFile header (0x2C bytes: the size
of what follows, the external size and the nine block sizes), then the XAssetList and the assets.

Single player (iw5sp_ship) ships every zone unsigned. Its DB_LoadXFile (14008E700) takes both magics, as
multiplayer's does, and passes `magic != IWffu100` to 14008E9C0, which clears the inflater's not-ready latch
(1404F89F0, -1 in the image) and calls 14008E500 with it: for an unsigned zone that is inflateInit on the bytes
after the 0x15-byte header, with no hash blocks: the whole rest of the file is the zlib stream.

Usage:  fastfile.py ZONE.ff [OUT.bin]    prints the header and XFile, and writes the zone data to OUT.bin if given
"""
import hashlib
import struct
import sys
import zlib

MAGIC = b"IWff0100"
MAGIC_UNSIGNED = b"IWffu100"   # recognised by DB_LoadXFile (1400F4F30), then refused by 1400F5230
MAGIC_SIGNED_HEADER = b"IWffs100"
VERSION = 1
HEADER_SIZE = 0x15             # magic, version, u8, FILETIME
PIECE = 0x2000                 # DB_AuthLoad block (1400F4AC0, 1400F47A0)
HASHES_PER_BLOCK = 0x100       # 1400F47A0: after 0x100 data pieces the next piece is a hash block
SIG_HASH_AT = 0x0C             # SHA-256 of header[0x12C:0x1FD0]
SIG_AT = 0x2C                  # RSA-2048 signature (PSS, SHA-256, 8 bytes of salt, over the hash above; key at 140477690, 0x10E bytes)
NAME_AT = 0x12C                # zone name, 0x20 bytes, compared with the name being loaded
NAME_END_AT = 0x14B            # must be 0
MASTER_HASHES_AT = 0x150       # header.hash[n - 1] checks hash block n
SIGNED_END = 0x1FD0             # 1400F47A0 hashes 0x1EA4 bytes from NAME_AT and keeps 0x1FD0 of the block
XFILE_SIZE = 0x2C
XFILE_BLOCKS = 9


class FastFileError(ValueError):
    pass


def read_header(raw: bytes, build: str = "iw5mp_ship") -> dict:
    """Check the 0x15-byte header (DB_LoadXFile 1400F4F30; single player's 14008E700)."""
    if len(raw) < HEADER_SIZE:
        raise FastFileError("file shorter than the 0x15-byte header")
    magic = raw[:8]
    version, allow, filetime = struct.unpack_from("<IBQ", raw, 8)
    if magic == MAGIC_UNSIGNED and build != "iw5sp_ship":
        raise FastFileError("IWffu100: the Store multiplayer build refuses unsigned fastfiles (1400F5230: 'file not supported')")
    if magic not in (MAGIC, MAGIC_UNSIGNED):
        raise FastFileError(f"not an IW5 fastfile: magic {magic!r}")
    if version != VERSION:
        swapped = struct.unpack(">I", struct.pack("<I", version))[0]
        if swapped == VERSION:
            raise FastFileError("version 1 in big-endian order: a console fastfile")
        raise FastFileError(f"version {version}, expected {VERSION}")
    return {"magic": magic.decode(), "version": version, "allowOnlineUpdate": allow, "filetime": filetime,
            "signed": magic == MAGIC}


def read_signed_header(block: bytes, zone_name: str | None = None) -> dict:
    """The IWffs100 block (1400F47A0, first call)."""
    if len(block) != PIECE or block[:8] != MAGIC_SIGNED_HEADER:
        raise FastFileError("no IWffs100 header block")
    if block[NAME_END_AT] != 0:
        raise FastFileError("zone name in the signed header is not terminated")
    if hashlib.sha256(block[NAME_AT:SIGNED_END]).digest() != block[SIG_HASH_AT:SIG_HASH_AT + 32]:
        raise FastFileError("signed header: SHA-256 of the header tail does not match")
    name = block[NAME_AT:NAME_AT + 0x20].split(b"\0")[0].decode("latin-1")
    if zone_name is not None and name != zone_name:
        raise FastFileError(f"signed for zone {name!r}, loaded as {zone_name!r}")
    return {"name": name, "hash": block[SIG_HASH_AT:SIG_HASH_AT + 32], "signature": block[SIG_AT:SIG_AT + 0x100],
            "masterHashes": block[MASTER_HASHES_AT:SIGNED_END]}


def iter_pieces(raw: bytes, master: bytes):
    """Yield every verified data piece after the signed header, in file order."""
    pos = HEADER_SIZE + PIECE
    group = 0
    while pos < len(raw):
        hashes = raw[pos:pos + PIECE]
        expect = master[group * 32:group * 32 + 32]
        if len(hashes) != PIECE or hashlib.sha256(hashes).digest() != expect:
            raise FastFileError(f"hash block {group} at {pos:#x} does not match the header")
        pos += PIECE
        for i in range(HASHES_PER_BLOCK):
            if pos >= len(raw):
                return
            piece = raw[pos:pos + PIECE]
            if hashlib.sha256(piece).digest() != hashes[i * 32:i * 32 + 32]:
                # the last piece of a file is a whole 0x2000 too; a mismatch is corruption, not a short tail
                raise FastFileError(f"data piece {group}.{i} at {pos:#x} does not match its hash")
            pos += PIECE
            yield piece
        group += 1


def parse_xfile(data: bytes) -> dict:
    size, external_size, *blocks = struct.unpack_from(f"<{2 + XFILE_BLOCKS}I", data, 0)
    return {"size": size, "externalSize": external_size, "blockSize": blocks}


def read_zone(raw: bytes, zone_name: str | None = None, build: str | None = None) -> tuple[dict, bytes]:
    """Read a whole fastfile as `build` reads it; returns (header, zone data) after checking every hash (a signed
    zone) and the XFile size. With no build, the build that ships zones of its kind: single player's for an unsigned
    zone, multiplayer's for a signed one."""
    if build is None:
        build = "iw5sp_ship" if raw[:8] == MAGIC_UNSIGNED else "iw5mp_ship"
    header = read_header(raw, build)
    inflater = zlib.decompressobj()
    if header["signed"]:
        if build != "iw5mp_ship":
            raise FastFileError(f"a signed zone: {build}'s signed-block layer is not checked (its zones are unsigned)")
        header["signed"] = read_signed_header(raw[HEADER_SIZE:HEADER_SIZE + PIECE], zone_name)
        out = []
        for piece in iter_pieces(raw, header["signed"]["masterHashes"]):
            if inflater.eof:
                break
            out.append(inflater.decompress(piece))
    else:
        out = [inflater.decompress(raw[HEADER_SIZE:])]
        if inflater.unused_data:
            raise FastFileError(f"{len(inflater.unused_data)} bytes after the zlib stream")
    if not inflater.eof:
        raise FastFileError("zlib stream does not end")
    data = b"".join(out)
    if len(data) < XFILE_SIZE:
        raise FastFileError("zone data shorter than the XFile header")
    xfile = parse_xfile(data)
    if xfile["size"] != len(data) - XFILE_SIZE:
        raise FastFileError(f"XFile.size {xfile['size']} but {len(data) - XFILE_SIZE} bytes follow it")
    return header, data


def main(argv: list[str]) -> int:
    if len(argv) not in (2, 3):
        print(__doc__, file=sys.stderr)
        return 2
    with open(argv[1], "rb") as f:
        raw = f.read()
    header, data = read_zone(raw)
    xfile = parse_xfile(data)
    name = header["signed"]["name"] if header["signed"] else "(unsigned: no name)"
    print(f"{argv[1]}: zone {name!r}, {len(data)} bytes of zone data")
    print(f"  XFile size {xfile['size']}, externalSize {xfile['externalSize']}, blockSize {xfile['blockSize']}")
    if len(argv) == 3:
        with open(argv[2], "wb") as out:
            out.write(data)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
