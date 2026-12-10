#!/usr/bin/env python3
"""Materials (docs/assets/materials.md): every material every given zone links reads with material.py, and

- every texture's name hash is one of TEXTURE_NAMES, whose first and last characters are the stored ones;
- every shader argument that names a material texture or constant finds it in the material;
- every state bits entry decodes to known Direct3D values (no blend factor past the table, no 'disabled' blend
  factor while blending, no unknown cull mode);
- every stub technique set resolves in the zones loaded with it (common_mp first, as the game loads it).

    python3 tests/assets/test_materials.py <iw5mp_ship exe> <zone dir> [zone ...]
"""
import collections
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools' / 'assets'), str(ROOT / 'tools' / 'assets' / 'loaders'), str(ROOT / 'tests' / 'assets')]
import load  # noqa: E402
import material  # noqa: E402
import test_zones  # noqa: E402
import view  # noqa: E402

DEFAULT = ['common_mp', 'code_post_gfx_mp', 'ui_mp', 'patch_mp', 'mp_seatown']
DEFAULT_SP = ['common', 'code_post_gfx', 'ui', 'patch', 'so_ied_berlin', 'berlin']   # single player's (test_zones.SP_PINS)


def check(m):
    problems = []
    if m.get('stub'):
        return problems
    for t in m['textures']:
        n = t['name']
        if n is None:
            problems.append(f'texture hash {t["nameHash"]:08X} ({t["nameStart"]}...{t["nameEnd"]}) has no name')
        elif (n[0], n[-1]) != (t['nameStart'], t['nameEnd']):
            problems.append(f'{n}: stored characters {t["nameStart"]}...{t["nameEnd"]}')
    if m.get('techset_missing'):
        problems.append(f'technique set {m["techset"]} is in no zone loaded')
    for kind, tq in m['techniques'].items():
        s = tq['state']
        if s['cull'] is None:
            problems.append(f'{kind}: cull index 0')
        if s['blend'] and 'disabled' in (s['blend']['src'], s['blend']['dst']):
            problems.append(f'{kind}: blending with a disabled factor {s["blend"]}')
        for p in tq.get('passes', []):
            for a in p['args']:
                for k in ('texture', 'constant'):
                    if k in a and len(a[k]) == 8 and all(c in '0123456789ABCDEF' for c in a[k]):
                        problems.append(f'{kind}: argument {a["type"]} names {k} {a[k]}, not in the material')
    return problems


def main():
    exe, dest = sys.argv[1], Path(sys.argv[2])
    build = test_zones.build_of(exe)
    names = sys.argv[3:] or (DEFAULT_SP if build == 'iw5sp_ship' else DEFAULT)
    if 'common_mp' in names:
        names = ['common_mp'] + [n for n in names if n != 'common_mp']
    backing = load.image(exe)
    views = []
    failed = 0
    for name in names:
        data = test_zones.read(name, dest, build)
        views.append((name, view.View(load.ZoneLoad(data, backing).run())))
    techsets = material.Techsets([v for _, v in views])
    for name, v in views:
        n, stubs, bad, kinds = 0, 0, 0, collections.Counter()
        for mname, h in material.materials(v):
            m = material.read(v, h, techsets)
            n += 1
            stubs += bool(m.get('stub'))
            for t in m.get('textures', []):
                kinds[t['name']] += 1
            p = check(m)
            if p:
                bad += 1
                if bad <= 5:
                    print(f'FAIL {name}: {mname}: {p[:3]}')
        print(f"{'ok  ' if not bad else 'FAIL'} {name}: {n} materials ({stubs} stubs), textures "
              + ', '.join(f'{k} {c}' for k, c in kinds.most_common()))
        failed += bool(bad)
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
