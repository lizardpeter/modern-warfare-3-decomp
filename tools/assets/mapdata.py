#!/usr/bin/env python3
"""Maps as neutral data: the render world, the static models, the lights, the entities and the collision, the
reference reader the Forge importer ports (docs/assets/maps.md has every rule and the code it comes from).

    python3 tools/assets/mapdata.py <iw5mp_ship exe> <mp_zone.ff> [--summary]

`Map(view).read()` gives:

- world (gfx_map, GfxWorld): `surfaces`, each a material, a lightmap and reflection probe index and its triangles
  over the world's vertices (`vertices`: position, normal, tangent, binormal sign, color, uv, lightmap uv); brush
  models (the surface ranges entities draw), skies, the sun, the lightmap images (pixels: image.py, loaded with the
  zone) and the reflection probes (origin and image);
- static models (GfxStaticModelDrawInst): model, origin, the three axes, scale;
- lights (com_map, ComPrimaryLight);
- entities (map_ents: the entity string parsed into key/value dicts);
- collision (col_map_mp, clipMap_t): the terrain triangles, the brushes (each its bounds, contents and sides as
  planes; `brush_polygons` turns one into faces), the collision materials, the static models' collision and the
  submodels.

The world vertex (GfxWorldVertex, 0x2C) as the world vertex shaders read it (rows 2-13 of 140202610's element
table, e.g. lm_sun_fog_tc0_sm3): position and binormal sign (FLOAT4 at 0), color (D3DCOLOR at 0x10), uv and
lightmap uv (FLOAT4 at 0x14), normal (UBYTE4 at 0x24) and tangent (0x28) decoded as the model vertex's (xmodel.py
unit_vec). Surface i draws triCount triangles from draw.indices[baseIndex...], each index added to its firstVertex.
"""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / 'loaders'))
from xmodel import Reader, unit_vec  # noqa: E402

WORLD_VERTEX = 0x2C


def token_names(build='iw5mp_ship'):
    """Script token -> name, the build's own (tools/assets/tokens.py: the two builds' tokens differ)."""
    import json
    path = Path(__file__).resolve().parents[2] / 'analysis' / build / 'assets' / 'tokens.json'
    return {int(k): v for k, v in json.loads(path.read_text()).items()}


def parse_entities(text, names=None):
    """The entity string as G_ParseSpawnVars (14015D880) reads it: blocks of `{`, lines of a key and a quoted value,
    `}`. A key is a script token number (or, when not a number, text: the game hashes it into a token); keys are
    given by name where tokens.json has one, else as '#<token>'."""
    import re
    names = token_names() if names is None else names
    out, cur = [], None
    for line in text.splitlines():
        line = line.strip()
        if line == '{':
            cur = {}
        elif line == '}':
            if cur is not None:
                out.append(cur)
            cur = None
        elif cur is not None and line:
            m = re.match(r'(\S+)\s+"(.*)"$', line)
            if not m:
                continue
            key, value = m.groups()
            if key.isdigit():
                key = names.get(int(key), f'#{key}')
            cur[key] = value
    return out


class Map:
    def __init__(self, view):
        self.v = view
        self.r = Reader(view)
        self.by_type = {}
        for t, h in view.z.linked:
            self.by_type.setdefault(t, h)

    def _header(self, kind):
        from zone import ASSET_TYPES
        return self.by_type.get(ASSET_TYPES.index(kind))

    def world(self):
        h = self._header('gfx_map')
        if h is None:
            return None
        r, v = self.r, self.v
        G, D = 'GfxWorld', 'GfxWorldDraw'
        draw = r.at(G, 'draw', h)
        dpvs = r.at(G, 'dpvs', h)
        out = {'name': v.cstr(r.u(G, 'name', h)), 'baseName': v.cstr(r.u(G, 'baseName', h))}
        # vertices
        n = r.u(D, 'vertexCount', draw)
        vp = v.u64(r.at(D, 'vd', draw))
        raw = r.rd(vp, n * WORLD_VERTEX) if vp and n else b''
        verts = []
        for k in range(n):
            o = WORLD_VERTEX * k
            x, y, z, sign = struct.unpack_from('<4f', raw, o)
            cb, cg, cr, ca = raw[o + 0x10:o + 0x14]
            u, w, lu, lw = struct.unpack_from('<4f', raw, o + 0x14)
            nn, tt = struct.unpack_from('<2I', raw, o + 0x24)
            verts.append({'position': [x, y, z], 'binormal_sign': sign, 'color': [cr, cg, cb, ca], 'uv': [u, w],
                          'lightmap_uv': [lu, lw], 'normal': unit_vec(nn), 'tangent': unit_vec(tt)})
        out['vertices'] = verts
        ni = r.u(D, 'indexCount', draw)
        ip = r.u(D, 'indices', draw)
        indices = struct.unpack(f'<{ni}H', r.rd(ip, 2 * ni)) if ip and ni else ()
        # surfaces
        S = 'GfxSurface'
        sc = r.u(G, 'surfaceCount', h)
        sp = r.u('GfxWorldDpvsStatic', 'surfaces', dpvs)
        ss = r.L.sizeof(('struct', S))
        surfaces = []
        for k in range(sc):
            a = sp + k * ss
            tris = r.at(S, 'tris', a)
            first = r.u('srfTriangles_t', 'firstVertex', tris)
            base = r.u('srfTriangles_t', 'baseIndex', tris)
            tc = r.u('srfTriangles_t', 'triCount', tris)
            laf = r.rd(r.at(S, 'laf', a), 4)
            m = v.u64(r.at(S, 'material', a))
            surfaces.append({'material': v.asset_name('material', m) if m else None,
                             'lightmapIndex': laf[0], 'reflectionProbeIndex': laf[1], 'primaryLightIndex': laf[2],
                             'flags': laf[3], 'firstVertex': first,
                             'vertexCount': r.u('srfTriangles_t', 'vertexCount', tris),
                             'triangles': [[first + indices[base + 3 * t + c] for c in range(3)] for t in range(tc)]})
        out['surfaces'] = surfaces
        # brush models
        mc = r.u(G, 'modelCount', h)
        mp = r.u(G, 'models', h)
        es = r.L.sizeof(('struct', 'GfxBrushModel'))
        out['brushModels'] = [{'startSurface': r.u('GfxBrushModel', 'startSurfIndex', mp + k * es),
                               'surfaceCount': r.u('GfxBrushModel', 'surfaceCount', mp + k * es)}
                              for k in range(mc)]
        # static models
        smc = r.u('GfxWorldDpvsStatic', 'smodelCount', dpvs)
        dp = r.u('GfxWorldDpvsStatic', 'smodelDrawInsts', dpvs)
        es = r.L.sizeof(('struct', 'GfxStaticModelDrawInst'))
        models = []
        for k in range(smc):
            a = dp + k * es
            pl = struct.unpack('<13f', r.rd(a, 0x34))
            m = v.u64(r.at('GfxStaticModelDrawInst', 'model', a))
            models.append({'model': v.asset_name('xmodel', m) if m else None, 'origin': list(pl[0:3]),
                           'axis': [list(pl[3:6]), list(pl[6:9]), list(pl[9:12])], 'scale': pl[12],
                           'cullDist': r.u('GfxStaticModelDrawInst', 'cullDist', a),
                           'reflectionProbeIndex': r.u('GfxStaticModelDrawInst', 'reflectionProbeIndex', a),
                           'primaryLightIndex': r.u('GfxStaticModelDrawInst', 'primaryLightIndex', a)})
        out['staticModels'] = models
        # skies, lightmaps, reflection probes
        sky = v.asset('gfx_map', h, 2)
        out['skies'] = [{'image': (s.get('skyImage') or {}).get('name') if isinstance(s.get('skyImage'), dict)
                         else None, 'surfaces': s.get('skyStartSurfs')} for s in _list(sky.get('skies'))]
        d = sky['draw']
        out['lightmaps'] = [{'primary': _nm(l['primary']), 'secondary': _nm(l['secondary'])}
                            for l in _list(d.get('lightmaps'))]
        origins = _list(d.get('reflectionProbeOrigins'))
        out['reflectionProbes'] = [{'image': _nm(img), 'origin': origins[k]['origin'] if k < len(origins) else None}
                                   for k, img in enumerate(_list(d.get('reflectionProbes')))]
        out['sun'] = sky.get('sun')
        out['outdoorImage'] = _nm(sky.get('outdoorImage'))
        out['bounds'] = sky.get('bounds')
        return out

    def lights(self):
        h = self._header('com_map')
        if h is None:
            return []
        c = self.v.asset('com_map', h, 2)
        return _list(c.get('primaryLights'))

    def entities(self):
        h = self._header('map_ents')
        if h is None:
            return []
        r = self.r
        n = r.u('MapEnts', 'numEntityChars', h)
        text = r.rd(r.u('MapEnts', 'entityString', h), n).split(b'\0')[0].decode('latin-1')
        return parse_entities(text, token_names(self.v.build))

    def collision(self):
        h = self._header('col_map_mp')
        if h is None:
            return None
        r, v = self.r, self.v
        C = 'clipMap_t'
        info = r.at(C, 'info', h)
        I = 'ClipInfo'
        out = {'name': v.cstr(r.u(C, 'name', h))}
        nv, nt = r.u(C, 'vertCount', h), r.u(C, 'triCount', h)
        vp, tp = r.u(C, 'verts', h), r.u(C, 'triIndices', h)
        raw = r.rd(vp, 12 * nv) if vp and nv else b''
        out['vertices'] = [list(struct.unpack_from('<3f', raw, 12 * k)) for k in range(nv)]
        idx = struct.unpack(f'<{3 * nt}H', r.rd(tp, 6 * nt)) if tp and nt else ()
        out['triangles'] = [list(idx[3 * k:3 * k + 3]) for k in range(nt)]
        # materials
        nm = r.u(I, 'numMaterials', info)
        mp = r.u(I, 'materials', info)
        ms = r.L.sizeof(('struct', 'ClipMaterial'))
        mats = []
        for k in range(nm):
            a = mp + k * ms
            mats.append({'name': v.cstr(r.u('ClipMaterial', 'name', a)),
                         'surfaceFlags': r.u('ClipMaterial', 'surfaceFlags', a),
                         'contents': r.u('ClipMaterial', 'contents', a)})
        out['materials'] = mats
        # planes, brushes
        npl = r.u(I, 'planeCount', info)
        pp = r.u(I, 'planes', info)
        praw = r.rd(pp, 0x14 * npl) if pp and npl else b''
        planes = [struct.unpack_from('<4f', praw, 0x14 * k) for k in range(npl)]
        nb = r.u(I, 'numBrushes', info)
        bp, bbp, bcp = r.u(I, 'brushes', info), r.u(I, 'brushBounds', info), r.u(I, 'brushContents', info)
        bs = r.L.sizeof(('struct', 'cbrush_t'))
        brushes = []
        for k in range(nb):
            a = bp + k * bs
            ns = r.u('cbrush_t', 'numsides', a)
            sides_p = r.u('cbrush_t', 'sides', a)
            sides = []
            for j in range(ns):
                sa = sides_p + 0x10 * j
                plane_p = v.u64(sa)
                pi = (plane_p - pp) // 0x14 if pp else None
                pl = planes[pi] if pi is not None and 0 <= pi < npl else struct.unpack('<4f', r.rd(plane_p, 16))
                sides.append({'normal': list(pl[:3]), 'dist': pl[3],
                              'material': r.u('cbrushside_t', 'materialNum', sa)})
            # Bounds: midPoint, halfSize
            mid = struct.unpack('<3f', r.rd(bbp + 0x18 * k, 12)) if bbp else (0.0, 0.0, 0.0)
            half = struct.unpack('<3f', r.rd(bbp + 0x18 * k + 12, 12)) if bbp else (0.0, 0.0, 0.0)
            bmin = [m - h for m, h in zip(mid, half)]
            bmax = [m + h for m, h in zip(mid, half)]
            axial = r.u('cbrush_t', 'axialMaterialNum', a)
            brushes.append({'mins': list(bmin), 'maxs': list(bmax), 'axialMaterial': axial,
                            'contents': struct.unpack('<i', r.rd(bcp + 4 * k, 4))[0] if bcp else None,
                            'sides': sides})
        out['brushes'] = brushes
        # static models' collision
        ns = r.u(C, 'numStaticModels', h)
        sp = r.u(C, 'staticModelList', h)
        es = r.L.sizeof(('struct', 'cStaticModel_s'))
        out['staticModels'] = []
        for k in range(ns):
            a = sp + k * es
            m = v.u64(a)
            vals = struct.unpack('<12f', r.rd(a + 8, 48))
            out['staticModels'].append({'model': v.asset_name('xmodel', m) if m else None, 'origin': list(vals[:3]),
                                        'invScaledAxis': [list(vals[3:6]), list(vals[6:9]), list(vals[9:12])]})
        out['submodels'] = r.u(C, 'numSubModels', h)
        return out

    def read(self):
        return {'world': self.world(), 'lights': self.lights(), 'entities': self.entities(),
                'collision': self.collision()}


def brush_polygons(brush):
    """A brush's faces as polygons: the six axial planes of its bounds and its sides, each a large quad clipped by
    every other plane (the brush is their intersection). [(normal, [vertex, ...], material)]."""
    planes = []
    for axis in range(3):
        n = [0.0, 0.0, 0.0]
        n[axis] = 1.0
        planes.append((n, brush['maxs'][axis], ('axial', 1, axis)))
        n = [0.0, 0.0, 0.0]
        n[axis] = -1.0
        planes.append((n, -brush['mins'][axis], ('axial', 0, axis)))
    planes += [(s['normal'], s['dist'], s['material']) for s in brush['sides']]

    def dot(a, b):
        return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]

    def cross(a, b):
        return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]
    faces = []
    big = 1e5
    for i, (n, d, mat) in enumerate(planes):
        up = [0.0, 0.0, 1.0] if abs(n[2]) < 0.9 else [1.0, 0.0, 0.0]
        u = cross(up, n)
        lu = dot(u, u) ** 0.5
        u = [c / lu for c in u]
        w = cross(n, u)
        c0 = [n[k] * d for k in range(3)]
        poly = [[c0[k] + (su * u[k] + sw * w[k]) * big for k in range(3)]
                for su, sw in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
        for j, (m, e, _) in enumerate(planes):
            if j == i or not poly:
                continue
            out = []
            for a, b in zip(poly, poly[1:] + poly[:1]):
                da, db = dot(m, a) - e, dot(m, b) - e
                if da <= 0:
                    out.append(a)
                if (da < 0) != (db < 0) and da != db:
                    t = da / (da - db)
                    out.append([a[k] + (b[k] - a[k]) * t for k in range(3)])
            poly = out
        if len(poly) >= 3:
            faces.append((n, poly, mat))
    return faces


def _list(x):
    if x is None:
        return []
    return x if isinstance(x, list) else [x]


def _nm(x):
    return x.get('name') if isinstance(x, dict) else None


def main():
    import argparse
    import json
    import fastfile
    import load
    from view import View
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('exe')
    ap.add_argument('zone')
    ap.add_argument('--summary', action='store_true')
    a = ap.parse_args()
    with open(a.zone, 'rb') as f:
        _, data = fastfile.read_zone(f.read(), Path(a.zone).stem)
    v = View(load.ZoneLoad(data, load.image(a.exe)).run())
    m = Map(v).read()
    if a.summary:
        w, c = m['world'] or {}, m['collision'] or {}
        print(f"{w.get('name')}: {len(w.get('vertices', []))} vertices, {len(w.get('surfaces', []))} surfaces, "
              f"{sum(len(s['triangles']) for s in w.get('surfaces', []))} triangles, "
              f"{len(w.get('staticModels', []))} static models, {len(w.get('lightmaps', []))} lightmaps, "
              f"{len(w.get('reflectionProbes', []))} probes; {len(m['lights'])} lights; {len(m['entities'])} "
              f"entities; collision {len(c.get('triangles', []))} triangles, {len(c.get('brushes', []))} brushes")
    else:
        print(json.dumps(m, default=str))


if __name__ == '__main__':
    main()
