#!/usr/bin/env python3
"""Models (docs/assets/models.md): every model the given zones link reads with xmodel.py and passes check(): bones
named and after their parents, every surface loaded (stub surfaces resolved from the other zones given), weights for
every vertex on real bones summing to 1, triangles inside the vertices, unit normals and finite texture
coordinates. The base pose rebuilt from the local values is compared with baseMat; models whose stored pose differs
(the data's own: the view hands' tag_view) are listed, not failed.

    python3 tests/assets/test_xmodels.py <iw5mp_ship exe> <zone dir> [zone ...]
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools' / 'assets'), str(ROOT / 'tools' / 'assets' / 'loaders'), str(ROOT / 'tests' / 'assets')]
import load  # noqa: E402
import test_zones  # noqa: E402
import view  # noqa: E402
import xmodel  # noqa: E402

DEFAULT = ['common_mp', 'code_post_gfx_mp', 'patch_mp', 'mp_seatown']
DEFAULT_SP = ['code_post_gfx', 'patch', 'so_ied_berlin', 'berlin']   # single player's (test_zones.SP_PINS)


def main():
    exe, dest = sys.argv[1], Path(sys.argv[2])
    build = test_zones.build_of(exe)
    names = sys.argv[3:] or (DEFAULT_SP if build == 'iw5sp_ship' else DEFAULT)
    backing = load.image(exe)
    views = []
    for name in names:
        data = test_zones.read(name, dest, build)
        views.append((name, view.View(load.ZoneLoad(data, backing).run())))
    surfaces = xmodel.Surfaces([v for _, v in views])
    failed = 0
    for name, v in views:
        n = bad = 0
        notes = []
        for mname, h in xmodel.models(v):
            if (mname or '').startswith(','):
                continue
            m = xmodel.Model(v, h, surfaces)
            n += 1
            mine = []
            p = xmodel.check(m, mine)
            notes += [(mname, x) for x in mine]
            if p:
                bad += 1
                if bad <= 5:
                    print(f'FAIL {name}: {mname}: {p[:3]}')
        print(f"{'ok  ' if not bad else 'FAIL'} {name}: {n} models; stored base pose not the local one: "
              + (', '.join(f'{m} ({x[1][0]})' for m, x in notes) or 'none'))
        failed += bool(bad)
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
