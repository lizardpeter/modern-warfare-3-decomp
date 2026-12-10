#!/usr/bin/env python3
"""Sounds, string tables, raw files, calling cards and emblems (docs/assets/sounds.md, cards.md), and that
tokens.json is what tokens.py writes now:

- every raw file and script file of the zones inflates to its len;
- every loaded sound that is not a stub is PCM with dataLen bytes of samples and a whole number of blocks;
- every alias names a loaded sound or a streamed file;
- every row of the calling card, emblem and name plate tables resolves to a picture, but the default name plate:
  its material, playercard_blank_bg, is named only by the table (no MP zone holds a material of that name and no
  archive an image). Single player has no calling cards: with its exe the cards are not read.

The exe decides the build (single player's zones and tokens: ZONES_SP, analysis/iw5sp_ship/assets/tokens.json).

    python3 tests/assets/test_misc.py <iw5mp_ship or iw5sp_ship exe> <zone dir> <install folder or URL>
"""
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools' / 'assets'), str(ROOT / 'tools' / 'assets' / 'loaders'), str(ROOT / 'tests' / 'assets')]
import cards  # noqa: E402
import load  # noqa: E402
import rawdata  # noqa: E402
import sound  # noqa: E402
import test_zones  # noqa: E402
import tokens  # noqa: E402
import view  # noqa: E402

ZONES = ['code_post_gfx_mp', 'ui_mp', 'common_mp', 'patch_mp', 'mp_seatown']
ZONES_SP = ['code_post_gfx', 'ui', 'common', 'patch', 'so_ied_berlin', 'berlin']   # test_zones.SP_PINS


def main():
    exe, dest = sys.argv[1], Path(sys.argv[2])
    backing = load.image(exe)
    failed = 0
    build = backing.build
    names = {str(k): v for k, v in sorted(tokens.tokens(backing, build).items())}
    if json.loads(tokens.out_path(build).read_text()) != names:
        print(f'FAIL {tokens.out_path(build).relative_to(ROOT)} is not what tokens.py writes')
        failed += 1
    views = []
    for name in (ZONES_SP if build == 'iw5sp_ship' else ZONES):
        data = test_zones.read(name, dest, build)
        v = view.View(load.ZoneLoad(data, backing).run())
        views.append(v)
        raw = scripts = snds = 0
        problems = []
        for k, n, h, st in v.assets('rawfile'):
            try:
                rawdata.rawfile(v, h)
                raw += 1
            except Exception as e:
                problems.append(f'rawfile {n}: {e}')
        for k, n, h, st in v.assets('scriptfile'):
            try:
                rawdata.scriptfile(v, h)
                scripts += 1
            except Exception as e:
                problems.append(f'scriptfile {n}: {e}')
        for n, h in sound.loaded_sounds(v):
            if n.startswith(','):
                continue
            s = sound.loaded(v, h)
            snds += 1
            if s['wFormatTag'] != 1 or len(s['data']) != s['dataLen'] or s['dataLen'] % max(s['nBlockAlign'], 1):
                problems.append(f'loaded sound {n}: {s["wFormatTag"]} {s["dataLen"]}')
        al = sound.aliases(v)
        bad_alias = [a['aliasName'] for a in al if not a.get('file')]
        if bad_alias:
            problems.append(f'aliases without a file: {bad_alias[:3]}')
        print(f"{'ok  ' if not problems else 'FAIL'} {name}: {raw} raw files, {scripts} scripts, {snds} loaded sounds, "
              f"{len(al)} aliases" + (f': {problems[:3]}' if problems else ''))
        failed += bool(problems)
    if build == 'iw5sp_ship':
        sys.exit(1 if failed else 0)
    out = cards.Cards(views).read()
    missing = [(k, e['id']) for k, rows in out.items() for e in rows if not e['image']]
    ok = missing == [('nameplates', 'cardnameplate_default')]
    print(f"{'ok  ' if ok else 'FAIL'} cards: " + ', '.join(f'{k} {len(v)}' for k, v in out.items())
          + ('' if ok else f'; without a picture: {missing[:5]}'))
    failed += not ok
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
