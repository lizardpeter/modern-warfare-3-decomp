#!/usr/bin/env python3
"""The game's archives (main\\*.iwd, zip files) as the file system searches them (docs/assets/images.md).

FS_AddIwdFilesForGameDirectory (multiplayer 140302670, single player 1402B7150) lists main\\*.iwd (at most 0x80),
blanks the "localized_" prefix of the localized ones to ten spaces and sorts the names (1403068A0 / 1402BAB10: two
localized names put english first, anything else compares case-insensitively with \\ and : as /; ten spaces sort
before any letter, so the localized archives come first), then loads them in that order:
- a localized archive when the language after the prefix is one of the 15 the game knows (1402CA4B0 / 14028CB50);
  multiplayer further requires the name to be localized_<language>_iwNN.iwd with NN no more than that language's
  limit (english 11: the table at 1404B62F8);
- any other archive: multiplayer only iw_NN.iwd with NN below 37; single player every one.
Each loaded archive goes on the search path: a non-localized one at the front, a localized one after the
non-localized ones at the front. So the non-localized archives are searched first, the last loaded first, then the
localized ones, the last loaded first; a lookup (1402B7C40 in single player) skips a localized archive of another
language than the game's. Names are matched without regard to case or slash direction.

    iwd = Iwd('<install folder>' or 'https://r2.houseofkublai.com/mw3/DUMP', build='iw5mp_ship')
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


LANGUAGES = ['english', 'french', 'german', 'italian', 'spanish', 'british', 'russian', 'polish', 'korean',
             'taiwanese', 'japanese', 'chinese', 'thai', 'leet', 'czech']     # the table at 140569100 / 140508710
MP_LOCALIZED_MAX = [11, 12, 12, 12, 12, 12, 12, 11, 12, 12, 12, 12, 12, 12, 12]   # multiplayer's 1404B62F8


def _language(name):
    """The letters after "localized_" (1403067E0 / 1402BAA50)."""
    m = re.match(r'[A-Za-z]*', name[10:])
    return m.group(0).lower()


def search_order(names, language='english', build='iw5mp_ship'):
    """The archives the game searches, highest priority first."""
    def localized(n):
        return n[:10].lower() == 'localized_'

    def key(n):
        blank = ' ' * 10 + n[10:] if localized(n) else n
        text = blank.upper().replace('\\', '/').replace(':', '/')
        return (not localized(n), localized(n) and _language(n) != 'english', text)
    loaded = []
    for n in sorted(names, key=key):
        if localized(n):
            lang = _language(n)
            if lang not in LANGUAGES:
                continue
            if build == 'iw5mp_ship':
                m = re.fullmatch(rf'localized_{lang}_iw(\d\d)\.iwd', n, re.I)
                if not m or int(m.group(1)) > MP_LOCALIZED_MAX[LANGUAGES.index(lang)]:
                    continue
            if lang == language:
                loaded.append((True, n))
        elif build != 'iw5mp_ship' or ((m := re.fullmatch(r'iw_(\d\d)\.iwd', n, re.I)) and int(m.group(1)) < MAX_IWD):
            loaded.append((False, n))
    return [n for loc, n in reversed(loaded) if not loc] + [n for loc, n in reversed(loaded) if loc]


class Iwd:
    def __init__(self, where, language='english', archives=None, build='iw5mp_ship'):
        """where: an install folder (holding main\\) or the URL of one. archives: the main\\ names to use (default:
        every archive present, or for a URL every iw_NN and localized one that exists, probed in order). build: whose
        rules pick and order them."""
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
        for name in reversed(search_order(archives, language, build)):     # lowest priority first; later ones overwrite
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
