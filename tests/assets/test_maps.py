#!/usr/bin/env python3
"""Maps (docs/assets/maps.md): for each map zone, mapdata.py reads the world, the static models, the lights, the
entities and the collision, and

- every world triangle's vertices are inside the vertex buffer and every surface's triangles inside its own range
  (firstVertex, vertexCount);
- every surface has a material the zone links, every static model a model, every lightmap and reflection probe an
  image with loaded data (image.py reads it);
- the entity string parses into blocks with a classname, and the origins parse as three numbers;
- every collision triangle's vertices exist, every brush has its bounds and at least one face (brush_polygons).

    python3 tests/assets/test_maps.py <iw5mp_ship exe> <zone dir> [map zone ...]
"""
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools' / 'assets'), str(ROOT / 'tools' / 'assets' / 'loaders'), str(ROOT / 'tests' / 'assets')]
import image  # noqa: E402
import load  # noqa: E402
import mapdata  # noqa: E402
import test_zones  # noqa: E402
import view  # noqa: E402

DEFAULT = ['mp_seatown']
DEFAULT_SP = ['berlin']   # single player's (test_zones.SP_PINS)


def check(v, m):
    problems = []
    w = m['world']
    nv = len(w['vertices'])
    linked = {v.asset_name('material', h) for t, h in v.z.linked if t == 5}
    for k, s in enumerate(w['surfaces']):
        lo, hi = s['firstVertex'], s['firstVertex'] + s['vertexCount']
        if any(not lo <= i < hi or i >= nv for t in s['triangles'] for i in t):
            problems.append(f'surface {k}: a triangle outside its vertices')
            break
        if s['material'] not in linked:
            problems.append(f'surface {k}: material {s["material"]} not linked')
            break
    models = {v.asset_name('xmodel', h) for t, h in v.z.linked if t == 4}
    missing = {sm['model'] for sm in w['staticModels'] if sm['model'] not in models}
    if missing:
        problems.append(f'static models without a model: {sorted(missing)[:3]}')
    images = image.Images()
    heads = {v.asset_name('image', h): h for t, h in v.z.linked if t == 10}
    for lm in w['lightmaps']:
        for key in ('primary', 'secondary'):
            try:
                images.read(v, heads[lm[key]])
            except (image.ImageError, KeyError) as e:
                problems.append(f'lightmap {lm[key]}: {e}')
    for p in w['reflectionProbes']:
        try:
            images.read(v, heads[p['image']])
        except (image.ImageError, KeyError) as e:
            problems.append(f'reflection probe {p["image"]}: {e}')
    for e in m['entities']:
        if 'classname' not in e:
            problems.append(f'entity without a classname: {e}')
            break
        if 'origin' in e and len(e['origin'].split()) != 3:
            problems.append(f'entity origin {e["origin"]!r}')
            break
    c = m['collision']
    n = len(c['vertices'])
    if any(i >= n for t in c['triangles'] for i in t):
        problems.append('a collision triangle outside the vertices')
    empty = sum(1 for b in c['brushes'] if not mapdata.brush_polygons(b))
    if empty:
        problems.append(f'{empty} brushes with no face')
    return problems


def main():
    exe, dest = sys.argv[1], Path(sys.argv[2])
    build = test_zones.build_of(exe)
    names = sys.argv[3:] or (DEFAULT_SP if build == 'iw5sp_ship' else DEFAULT)
    backing = load.image(exe)
    failed = 0
    for name in names:
        data = test_zones.read(name, dest, build)
        v = view.View(load.ZoneLoad(data, backing).run())
        m = mapdata.Map(v).read()
        p = check(v, m)
        w, c = m['world'], m['collision']
        print(f"{'ok  ' if not p else 'FAIL'} {name}: {len(w['vertices'])} vertices, {len(w['surfaces'])} surfaces, "
              f"{len(w['staticModels'])} static models, {len(w['lightmaps'])} lightmaps, {len(m['lights'])} lights, "
              f"{len(m['entities'])} entities, {len(c['triangles'])} collision triangles, {len(c['brushes'])} "
              f"brushes" + (f': {p[:3]}' if p else ''))
        failed += bool(p)
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
