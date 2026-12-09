#!/usr/bin/env python3
"""A multiplayer install with only what the given maps use: the fast files plus one iw_00.iwd (and one
localized_<language>_iw00.iwd) holding just the textures and streamed sounds those fast files name.

    python3 tools/trim_install.py --source <install folder or URL> --out <folder> [--map mp_seatown ...]

The source is an install folder (the one holding main\\ and zone\\) or the base URL of one (the R2 copy:
https://r2.houseofkublai.com/mw3/DUMP); from a URL only the bytes needed are fetched (range requests). The full
install's main\\ is 24 archives, 8.6 GB: textures in iw_00-iw_10, streamed sounds in iw_11-iw_19, voice in the
localized ones. A Seatown match names about 1 GB of them.

Why this works (docs/install.md): the file system (FS_AddIwdFilesForGameDirectory, Store 140302670) loads every
main\\iw_NN.iwd with NN below 37 and localized_<language>_iwNN.iwd, sorted, later archives searched first, and needs
fileSysCheck.cfg to be found; "IWD modified." only compares an archive with the checksum it had when it was first
loaded in the same run. Nothing checks which archives exist, their sizes or their checksums against a list. The
original archives' entries are copied byte for byte (still compressed, same CRC), never re-encoded.

What is kept: every file whose path a loaded fast file names (as a printable run or the tail of one: the image "xp"
failed the first version, which skipped names under three letters) (images\\<image>.iwi for each image name, sound\\<path>
for each streamed sound path, with or without its extension) and every file that is neither a texture nor a sound
(fileSysCheck.cfg). A name built at run time and never written in a fast file would be missed: a missing texture or
a silent sound, which the smoke run would show.
"""
import argparse
import concurrent.futures
import json
import re
import shutil
import struct
import subprocess
import sys
import time
import urllib.request
import zlib
from pathlib import Path

STARTUP_ZONES = ["code_pre_gfx_mp", "localized_code_pre_gfx_mp", "code_post_gfx_mp", "localized_code_post_gfx_mp",
                 "ui_mp", "localized_ui_mp", "common_mp", "localized_common_mp", "patch_mp"]
MAX_IWD = 37  # FS_AddIwdFilesForGameDirectory loads iw_00 to iw_36


class Source:
    """An install folder or the URL of one."""

    def __init__(self, where):
        self.url = where.rstrip("/") if re.match(r"https?://", where) else None
        self.path = None if self.url else Path(where)

    def exists(self, rel):
        if self.path:
            return (self.path / rel).is_file()
        try:
            return self._fetch(rel, 0, 0) is not None
        except RuntimeError:
            return False

    def size(self, rel):
        if self.path:
            return (self.path / rel).stat().st_size
        out = subprocess.run(["curl", "-fsSI", "--retry", "3", "--connect-timeout", "20", "--max-time", "60",
                              f"{self.url}/{rel}"],
                             capture_output=True, text=True)
        if out.returncode:
            raise RuntimeError(f"{rel}: not found")
        return int(re.search(r"(?im)^content-length:\s*(\d+)", out.stdout).group(1))

    def read(self, rel, start=0, end=None):
        """Bytes start..end (inclusive) of a file, or all of it."""
        if self.path:
            with open(self.path / rel, "rb") as f:
                f.seek(start)
                return f.read(-1 if end is None else end - start + 1)
        return self._fetch(rel, start, end)

    def _fetch(self, rel, start, end):
        # curl, not urllib: Cloudflare refuses Python's default client. curl's --retry covers timeouts and 5xx; a
        # transfer the CDN cuts or resets (curl 18, 52, 56, 92...) or one that stalls is retried here, a short ranged
        # read too. An HTTP error (22: a missing archive's 404) is final: exists() probes many names that aren't there.
        cmd = ["curl", "-fsS", "--retry", "3", "--connect-timeout", "20", "--speed-limit", "65536", "--speed-time", "20",
               "--max-time", "600"]
        if start or end is not None:
            cmd += ["-r", f"{start}-{'' if end is None else end}"]
        want = None if end is None else end - start + 1
        for attempt in range(4):
            out = subprocess.run(cmd + [f"{self.url}/{rel}"], capture_output=True)
            if out.returncode:
                error = out.stderr.decode(errors='replace').strip()
                if out.returncode not in TRANSIENT_CURL_ERRORS:
                    break
            elif want is not None and len(out.stdout) != want:
                error = f"{len(out.stdout)} bytes of {want}"
            else:
                return out.stdout
            time.sleep(2 * (attempt + 1))
        raise RuntimeError(f"{rel}: {error}")


# curl exit codes worth another try: couldn't connect (7), partial file (18), timeout or stall (28), SSL connect (35),
# empty reply (52), send/receive failure (55, 56), HTTP/2 stream error (92), HTTP/3 (95)
TRANSIENT_CURL_ERRORS = {7, 18, 28, 35, 52, 55, 56, 92, 95}


def fastfile_data(raw):
    """A fast file's zone data: IWff0100, unsigned (one zlib stream) or IWffs100 signed (the stream in 2 MB pieces,
    each followed by 8 KB of hashes)."""
    if raw[:8] != b"IWff0100":
        raise ValueError("not an IWff0100 fast file")
    start = raw.find(b"\x78", 0x15)
    if b"IWffs100" in raw[:0x40]:
        start = 0x4015
        stream = b"".join(raw[p:p + 0x200000] for p in range(start, len(raw), 0x202000))
    else:
        stream = raw[start:]
    return zlib.decompressobj().decompress(stream)


def names_in(data):
    """Every printable run in the zone data, lower case, and its tails up to 8 bytes in: asset names and paths are
    written null-terminated, sometimes right after a field whose bytes happen to be printable. Names can be one or two
    letters long (the image 'xp')."""
    names = set()
    for run in re.findall(rb"[\x20-\x7e]+", data):
        run = run.decode("latin1").lower()
        for i in range(min(len(run), 9)):
            names.add(run[i:])
    return names


def central_directory(src, rel):
    """[(name, local header offset, compressed size, header fields)] of a zip (no zip64: iwds are under 4 GB)."""
    size = src.size(rel)
    tail = src.read(rel, max(0, size - 65557), size - 1)
    i = tail.rfind(b"PK\x05\x06")
    if i < 0:
        raise ValueError(f"{rel}: no end of central directory")
    count, cd_size, cd_offset = struct.unpack("<HII", tail[i + 10:i + 20])
    cd = src.read(rel, cd_offset, cd_offset + cd_size - 1)
    entries, p = [], 0
    for _ in range(count):
        fields = struct.unpack("<IHHHHHHIIIHHHHHII", cd[p:p + 46])
        name_len, extra_len, comment_len = fields[10], fields[11], fields[12]
        name = cd[p + 46:p + 46 + name_len]
        entries.append({"name": name, "method": fields[4], "time": fields[5], "date": fields[6], "crc": fields[7],
                        "csize": fields[8], "usize": fields[9], "flags": fields[3], "version": fields[2],
                        "offset": fields[16], "iwd": rel})
        p += 46 + name_len + extra_len + comment_len
    return entries


def wanted(entry, names):
    path = entry["name"].decode("latin1").lower().replace("\\", "/")
    if path.endswith("/"):
        return False
    if path.startswith("images/"):
        stem = path[len("images/"):]
        return stem.rsplit(".", 1)[0] in names or stem in names
    if path.startswith("sound/"):
        stem = path[len("sound/"):]
        return stem in names or stem.rsplit(".", 1)[0] in names or path in names
    return True  # fileSysCheck.cfg and anything else that isn't a texture or a sound


FETCH_WORKERS = 8  # ranged reads at once: one at a time, a slow or resetting CDN stretched staging past the job's limit


def fetch_data(src, entries):
    """Each entry's compressed bytes, reading adjacent entries of one archive in one request; the requests of all the
    archives run FETCH_WORKERS at a time."""
    by_iwd = {}
    for e in entries:
        by_iwd.setdefault(e["iwd"], []).append(e)
    jobs = []
    for rel, group in by_iwd.items():
        group.sort(key=lambda e: e["offset"])
        # a local header is 30 bytes + name + extra; allow 1 KB of extra, then read the spans in batches
        spans, cur = [], None
        for e in group:
            lo, hi = e["offset"], e["offset"] + 30 + len(e["name"]) + 1024 + e["csize"]
            if cur and lo - cur[1] < (1 << 20) and hi - cur[0] < (64 << 20):
                cur[1] = max(cur[1], hi)
                cur[2].append(e)
            else:
                cur = [lo, hi, [e]]
                spans.append(cur)
        size = src.size(rel)
        jobs += [(rel, lo, min(hi, size), members) for lo, hi, members in spans]

    def fetch(job):
        rel, lo, hi, members = job
        blob = src.read(rel, lo, hi - 1)
        for e in members:
            at = e["offset"] - lo
            if blob[at:at + 4] != b"PK\x03\x04":
                raise ValueError(f"{rel}: no local header for {e['name']!r}")
            name_len, extra_len = struct.unpack("<HH", blob[at + 26:at + 30])
            start = at + 30 + name_len + extra_len
            e["data"] = blob[start:start + e["csize"]]
            if len(e["data"]) != e["csize"]:
                raise ValueError(f"{rel}: short read for {e['name']!r}")

    with concurrent.futures.ThreadPoolExecutor(FETCH_WORKERS) as pool:
        list(pool.map(fetch, jobs))  # list(): the first error is raised here
    for rel, group in by_iwd.items():
        print(f"  {rel}: {len(group)} files", flush=True)


def write_iwd(path, entries):
    """A zip of the entries, their compressed data and CRCs unchanged."""
    path.parent.mkdir(parents=True, exist_ok=True)
    central = []
    with open(path, "wb") as f:
        for e in sorted(entries, key=lambda e: e["name"].lower()):
            offset = f.tell()
            f.write(struct.pack("<IHHHHHIIIHH", 0x04034B50, e["version"], e["flags"] & ~0x8, e["method"], e["time"],
                                e["date"], e["crc"], e["csize"], e["usize"], len(e["name"]), 0))
            f.write(e["name"])
            f.write(e["data"])
            central.append(struct.pack("<IHHHHHHIIIHHHHHII", 0x02014B50, 20, e["version"], e["flags"] & ~0x8,
                                       e["method"], e["time"], e["date"], e["crc"], e["csize"], e["usize"],
                                       len(e["name"]), 0, 0, 0, 0, 0, offset) + e["name"])
        cd_offset = f.tell()
        for c in central:
            f.write(c)
        f.write(struct.pack("<IHHHHIIH", 0x06054B50, 0, 0, len(central), len(central), f.tell() - cd_offset,
                            cd_offset, 0))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--source", required=True, help="install folder, or its base URL")
    ap.add_argument("--out", required=True, help="the trimmed install (main\\ and zone\\)")
    ap.add_argument("--map", action="append", default=[], help="a map to keep (default mp_seatown); repeatable")
    ap.add_argument("--language", default="english")
    ap.add_argument("--max-archive-mb", type=int, default=0,
                    help="split main\\iw_00.iwd into iw_00, iw_01, ... of at most this size (0: one archive)")
    args = ap.parse_args()
    src, out = Source(args.source), Path(args.out)
    maps = args.map or ["mp_seatown"]

    zones = STARTUP_ZONES + [z for m in maps for z in (m, f"{m}_load", f"patch_{m}")]
    names = set()
    for zone in zones:
        rel = f"zone/{args.language}/{zone}.ff"
        if not src.exists(rel):
            if zone.startswith("patch_mp_"):
                continue  # not every map has a patch zone
            sys.exit(f"{rel}: missing")
        raw = src.read(rel)
        names |= names_in(fastfile_data(raw))
        dest = out / rel
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_bytes(raw)
        print(f"{rel}: {len(raw) / 1e6:.1f} MB", flush=True)

    archives = [f"main/iw_{n:02d}.iwd" for n in range(MAX_IWD)]
    archives += [f"main/localized_{args.language}_iw{n:02d}.iwd" for n in range(MAX_IWD)]
    kept = {"main": {}, "localized": {}}  # path -> entry; a later archive replaces an earlier one, as the game searches
    total = 0
    def directory(rel):
        return central_directory(src, rel) if src.exists(rel) else None

    with concurrent.futures.ThreadPoolExecutor(FETCH_WORKERS) as pool:
        directories = list(pool.map(directory, archives))  # in the archives' order: a later one replaces an earlier
    for rel, entries in zip(archives, directories):
        if entries is None:
            continue
        group = "localized" if "/localized_" in rel else "main"
        for e in entries:
            total += e["csize"]
            if wanted(e, names):
                kept[group][e["name"].lower()] = e
    if not any(e["name"].lower() == b"filesyscheck.cfg" for e in kept["main"].values()):
        sys.exit("no fileSysCheck.cfg in the source's iw_NN.iwd archives: the game won't start without it")

    report = {}
    for group, pattern in (("main", "main/iw_{:02d}.iwd"), ("localized", f"main/localized_{args.language}_iw{{:02d}}.iwd")):
        entries = sorted(kept[group].values(), key=lambda e: e["name"].lower())
        if not entries:
            continue
        print(f"{pattern.format(0)}: {len(entries)} files from {len({e['iwd'] for e in entries})} archives", flush=True)
        fetch_data(src, entries)
        # each path is in one archive only, so the order the game searches them in doesn't matter
        parts, cur, size = [], [], 0
        limit = args.max_archive_mb << 20
        for e in entries:
            if limit and cur and size + e["csize"] > limit:
                parts.append(cur)
                cur, size = [], 0
            cur.append(e)
            size += e["csize"] + 76 + 2 * len(e["name"])
        parts.append(cur)
        for n, part in enumerate(parts):
            target = pattern.format(n)
            write_iwd(out / target, part)
            report[target] = [e["name"].decode("latin1") for e in part]
    (out / "trim_install.json").write_text(json.dumps({"maps": maps, "zones": zones, "archives": report}, indent=1))
    kept_bytes = sum(e["csize"] for g in kept.values() for e in g.values())
    print(f"kept {kept_bytes / 1e9:.2f} GB of the archives' {total / 1e9:.2f} GB")


if __name__ == "__main__":
    main()
