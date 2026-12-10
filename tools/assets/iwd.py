#!/usr/bin/env python3
"""The game's archives (main\\*.iwd, zip files) as the file system searches them (docs/assets/images.md).

FS_AddIwdFilesForGameDirectory (Store 140302670) lists main\\*.iwd, keeps iw_NN with NN below 37 and
localized_<language>_iwNN, sorts the names and puts each archive at the front of the search path in that order: a
file in an archive later in the sort wins. Names are matched without regard to case or slash direction.

    iwd = Iwd('<install folder>' or 'https://r2.houseofkublai.com/mw3/DUMP')
    iwd.read('images/xp.iwi')

From a URL only the central directories and the files read are fetched (range requests, tools/trim_install.py's
Source).
"""
import re
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import trim_install  # noqa: E402

MAX_IWD = trim_install.MAX_IWD


def search_order(names, language='english'):
    """The archives the game loads, highest priority first."""
    keep = [n for n in names
            if (m := re.fullmatch(r'iw_(\d\d)\.iwd', n, re.I)) and int(m.group(1)) < MAX_IWD
            or re.fullmatch(rf'localized_{language}_iw\d\d\.iwd', n, re.I)]
    return sorted(keep, key=str.lower, reverse=True)


class Iwd:
    def __init__(self, where, language='english', archives=None):
        """where: an install folder (holding main\\) or the URL of one. archives: the main\\ names to use (default:
        every archive present, or for a URL every iw_NN and localized one that exists, probed in order)."""
        self.src = trim_install.Source(where)
        if archives is None:
            if self.src.path:
                archives = [p.name for p in (self.src.path / 'main').glob('*.iwd')]
            else:
                archives = []
                for n in range(MAX_IWD):
                    if not self.src.exists(f'main/iw_{n:02d}.iwd'):
                        break
                    archives.append(f'iw_{n:02d}.iwd')
                for n in range(100):
                    name = f'localized_{language}_iw{n:02d}.iwd'
                    if not self.src.exists(f'main/{name}'):
                        break
                    archives.append(name)
        self.files = {}
        for name in reversed(search_order(archives, language)):     # lowest priority first; later ones overwrite
            for e in trim_install.central_directory(self.src, f'main/{name}'):
                path = e['name'].decode('latin1').replace('\\', '/').lower()
                if not path.endswith('/'):
                    self.files[path] = e

    def entry(self, path):
        return self.files.get(path.replace('\\', '/').lower())

    def read(self, path):
        """The file's bytes, or None when no archive has it."""
        e = self.entry(path)
        if e is None:
            return None
        head = self.src.read(e['iwd'], e['offset'], e['offset'] + 29)
        if head[:4] != b'PK\x03\x04':
            raise ValueError(f'{e["iwd"]}: no local header for {path}')
        start = e['offset'] + 30 + int.from_bytes(head[26:28], 'little') + int.from_bytes(head[28:30], 'little')
        raw = self.src.read(e['iwd'], start, start + e['csize'] - 1) if e['csize'] else b''
        if e['method'] == 0:
            data = raw
        elif e['method'] == 8:
            data = zlib.decompress(raw, -15)
        else:
            raise ValueError(f'{path}: compression method {e["method"]}')
        if len(data) != e['usize'] or zlib.crc32(data) != e['crc']:
            raise ValueError(f'{path}: size or CRC differs from the archive\'s directory')
        return data
