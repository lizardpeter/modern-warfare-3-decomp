#!/usr/bin/env python3
"""Export zones to ordinary files with the readers (docs/assets/): textures as PNG (and DDS), models and maps as
glTF binaries, animations as glTF and JSON, materials, entities, lights and collision as JSON, sounds as WAV,
calling cards and emblems as PNG with their table, string tables as CSV, raw and script files as they are.

    python3 tools/assets/export.py <iw5mp_ship or iw5sp_ship exe> <zone dir> <install folder or URL> --out DIR
        [--map mp_seatown ...] [--only textures,models,materials,anims,maps,sounds,cards,tables,raw]

The startup zones load first, in the game's order (multiplayer's or single player's, by the exe), then each --map
with its _load zone (single player's levels have none); stubs resolve across them
as the game resolves them. Layout of DIR:

    textures/<image>.png (.dds with --dds)   materials/<material>.json   models/<model>.glb
    anims/<anim>.glb and .json                maps/<map>/world.glb, static_models.json, entities.json,
    sounds/<path>.wav                         lights.json, collision.json
    cards/{titles,emblems,nameplates}/<id>.png and cards.json
    tables/<path>.csv                         raw/<path>   scripts/<path> (+ .bytecode)   localize.json
"""
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / 'loaders'))
import gltf  # noqa: E402

STARTUP = ['code_pre_gfx_mp', 'localized_code_pre_gfx_mp', 'code_post_gfx_mp', 'localized_code_post_gfx_mp',
           'ui_mp', 'localized_ui_mp', 'common_mp', 'localized_common_mp', 'patch_mp']
# single player's (the list 1400813F0 loads: code_post_gfx, ui, common, patch, none localized; code_pre_gfx first)
STARTUP_SP = ['code_pre_gfx', 'code_post_gfx', 'ui', 'common', 'patch']
KINDS = ['textures', 'models', 'materials', 'anims', 'maps', 'sounds', 'cards', 'tables', 'raw']


def safe(name):
    """A file name for an asset name: the characters export can write on every system."""
    out = ''.join(c if c.isalnum() or c in '._-/' else '_' for c in name.lstrip(','))
    return out.strip('/') or '_'


class Exporter:
    def __init__(self, exe, zones, install, out, dds=False, textures=True):
        import image
        import iwd
        import load
        import material
        import xmodel
        from view import View
        import fastfile
        self.out = Path(out)
        self.backing = load.image(exe)
        self.views, self.names = [], []
        for z in zones:
            path = Path(z)
            _, data = fastfile.read_zone(path.read_bytes(), path.stem)
            self.views.append(View(load.ZoneLoad(data, self.backing).run()))
            self.names.append(path.stem)
            print(f'loaded {path.stem}', flush=True)
        self.images = image.Images(iwd.Iwd(install, build=self.backing.build) if install else None, self.views,
                                   image.wavelet_tables(self.backing))
        self.techsets = material.Techsets(self.views)
        self.surfaces = xmodel.Surfaces(self.views)
        self.dds = dds
        self.with_textures = textures
        self.done_textures = set()

    def _path(self, *parts):
        p = self.out.joinpath(*parts)
        p.parent.mkdir(parents=True, exist_ok=True)
        return p

    # --- textures ---
    def texture(self, view, header):
        """The image as textures/<name>.png (once); its relative path, or None when it has no pixels."""
        import image
        if not self.with_textures:
            return None
        name = view.asset_name('image', header) or ''
        key = name.lstrip(',')
        rel = f'textures/{safe(key)}.png'
        if key in self.done_textures:
            return rel if self.out.joinpath(rel).exists() else None
        self.done_textures.add(key)
        try:
            img = self.images.read(view, header)
            image.to_png(img, self._path(rel))
            if self.dds:
                self._path(f'textures/{safe(key)}.dds').write_bytes(image.dds_bytes(img))
            return rel
        except Exception as e:
            print(f'  texture {name}: {e}')
            return None

    def image_header(self, view, name):
        for t, h in view.z.linked:
            if t == 10 and view.asset_name('image', h) == name:
                return h
        return None

    def material(self, view, header, write=True):
        """The material read, written to materials/<name>.json; and the colour map's texture path."""
        import material
        m = material.read(view, header, self.techsets)
        name = m['name'] or ''
        tex = None
        for t in sorted(m.get('textures', []), key=lambda t: t['semantic'] != 'color_map'):
            if t.get('image'):
                h = self.image_header(view, t['image'])
                if h is not None:
                    p = self.texture(view, h)
                    if t['semantic'] == 'color_map' and p:
                        tex = p
        if write:
            self._path(f'materials/{safe(name)}.json').write_text(json.dumps(m, indent=1, default=str))
        return m, tex

    def textures(self):
        for v in self.views:
            for t, h in v.z.linked:
                if t == 10:
                    self.texture(v, h)

    def materials(self):
        import material
        for v in self.views:
            for name, h in material.materials(v):
                if not (name or '').startswith(','):
                    self.material(v, h)

    # --- models ---
    def model(self, view, header, lod=0):
        import xmodel
        m = xmodel.Model(view, header, self.surfaces)
        bones = m.bones()
        g = gltf.Glb()
        nodes = []
        for b in bones:
            parent = nodes[b['parent']] if b['parent'] >= 0 else 0
            nodes.append(g.node({'name': b['name'] or f'bone{len(nodes)}', 'rotation': gltf.normalize(b['quat']),
                                 'translation': b['trans']}, parent))
        skin = None
        if bones:
            ibm = [gltf.inverse_rigid(gltf.quat_matrix(b.get('base_quat', [0, 0, 0, 1]), b.get('base_trans', [0, 0, 0])))
                   for b in bones]
            g.g.setdefault('skins', []).append({'joints': nodes, 'skeleton': nodes[0],
                                                'inverseBindMatrices': g.accessor(ibm, 'MAT4')})
            skin = 0
        lods = m.lods()
        mats = m.materials()
        addrs = m.surface_addresses()
        prims = []
        for i in (lods[lod]['surfaces'] if lods else []):
            if addrs[i] is None:
                continue
            s = m.surface(addrs[i], mats[i])
            if not s['vertex_count'] or not s['triangles']:
                continue
            mat_name = mats[i] or ''
            tex = None
            for v2 in self.views:
                hit = next((h for n, h in __import__('material').materials(v2) if n == mat_name), None)
                if hit is not None:
                    tex = self.material(v2, hit, write=False)[1]
                    break
            attrs = {'POSITION': g.accessor([tuple(p) for p in s['positions']], 'VEC3', target=34962),
                     'NORMAL': g.accessor([tuple(gltf.normalize(n + [0])[:3]) for n in s['normals']], 'VEC3',
                                          target=34962),
                     'TEXCOORD_0': g.accessor([tuple(u) for u in s['uvs']], 'VEC2', target=34962),
                     'COLOR_0': g.accessor([tuple(c) for c in s['colors']], 'VEC4', 'B', 34962, normalized=True)}
            if skin is not None:
                joints, weights = [], []
                for ws in s['weights']:
                    ws = sorted(ws, key=lambda x: -x[1])[:4] + [(0, 0.0)] * (4 - min(4, len(ws)))
                    joints.append(tuple(min(b, len(bones) - 1) for b, _ in ws))
                    total = sum(w for _, w in ws) or 1.0
                    weights.append(tuple(w / total for _, w in ws))
                attrs['JOINTS_0'] = g.accessor(joints, 'VEC4', 'H', 34962)
                attrs['WEIGHTS_0'] = g.accessor(weights, 'VEC4', target=34962)
            idx = g.accessor([i for t in s['triangles'] for i in (t[0], t[2], t[1])], 'SCALAR', 'I', 34963)
            prims.append({'attributes': attrs, 'indices': idx,
                          'material': g.material(mat_name, f'../{tex}' if tex else None)})
        if prims:
            mesh_node = {'name': m.name, 'mesh': g.mesh(m.name, prims)}
            if skin is not None:
                mesh_node['skin'] = skin
            g.node(mesh_node)
        g.write(self._path(f'models/{safe(m.name)}.glb'))

    def models(self):
        import xmodel
        for v in self.views:
            for name, h in xmodel.models(v):
                if not (name or '').startswith(','):
                    try:
                        self.model(v, h)
                    except Exception as e:
                        print(f'  model {name}: {e}')

    # --- animations ---
    def anims(self):
        import xanim
        for v in self.views:
            for name, h in xanim.anims(v):
                if (name or '').startswith(','):
                    continue
                a = xanim.Anim(v, h).read()
                self._path(f'anims/{safe(name)}.json').write_text(json.dumps(a, default=str))
                g = gltf.Glb()
                rate = a['framerate'] or 30.0
                channels, samplers = [], []
                for p in a['parts']:
                    node = g.node({'name': p['name'] or 'part'})
                    for path, keys, fix in (('rotation', p['rot']['keys'] if p['rot'] else None, gltf.normalize),
                                            ('translation', p['trans']['keys'] if p['trans'] else None, list)):
                        if not keys:
                            continue
                        t = g.accessor([k[0] / rate for k in keys], 'SCALAR')
                        out = g.accessor([tuple(fix(k[1])) for k in keys], 'VEC4' if path == 'rotation' else 'VEC3')
                        samplers.append({'input': t, 'output': out, 'interpolation': 'LINEAR'})
                        channels.append({'sampler': len(samplers) - 1, 'target': {'node': node, 'path': path}})
                if channels:
                    g.g['animations'] = [{'name': name, 'channels': channels, 'samplers': samplers}]
                g.write(self._path(f'anims/{safe(name)}.glb'))

    # --- maps ---
    def maps(self):
        import mapdata
        for v, zname in zip(self.views, self.names):
            mp = mapdata.Map(v)
            if mp._header('gfx_map') is None:
                continue
            m = mp.read()
            w = m['world']
            base = f'maps/{zname}'
            g = gltf.Glb()
            verts = w['vertices']
            by_mat = {}
            for s in w['surfaces']:
                by_mat.setdefault(s['material'], []).extend(s['triangles'])
            prims = []
            import material
            for mat_name, tris in by_mat.items():
                used = sorted({i for t in tris for i in t})
                remap = {o: n for n, o in enumerate(used)}
                tex = None
                hit = next((h for n, h in material.materials(v) if n == mat_name), None)
                if hit is not None:
                    tex = self.material(v, hit, write=False)[1]
                pv = [verts[i] for i in used]
                attrs = {'POSITION': g.accessor([tuple(x['position']) for x in pv], 'VEC3', target=34962),
                         'NORMAL': g.accessor([tuple(gltf.normalize(x['normal'] + [0])[:3]) for x in pv], 'VEC3',
                                              target=34962),
                         'TEXCOORD_0': g.accessor([tuple(x['uv']) for x in pv], 'VEC2', target=34962),
                         'TEXCOORD_1': g.accessor([tuple(x['lightmap_uv']) for x in pv], 'VEC2', target=34962),
                         'COLOR_0': g.accessor([tuple(x['color']) for x in pv], 'VEC4', 'B', 34962, normalized=True)}
                idx = g.accessor([remap[i] for t in tris for i in (t[0], t[2], t[1])], 'SCALAR', 'I', 34963)
                prims.append({'attributes': attrs, 'indices': idx,
                              'material': g.material(mat_name, f'../../{tex}' if tex else None)})
            g.node({'name': w['name'], 'mesh': g.mesh(w['name'], prims)})
            g.write(self._path(f'{base}/world.glb'))
            for lm in w['lightmaps']:
                for key in ('primary', 'secondary'):
                    h = self.image_header(v, lm[key])
                    if h is not None:
                        self.texture(v, h)
            for key, value in (('static_models', w['staticModels']), ('entities', m['entities']),
                               ('lights', m['lights']), ('collision', m['collision'])):
                self._path(f'{base}/{key}.json').write_text(json.dumps(value, default=str))
            info = {k: w[k] for k in ('name', 'baseName', 'brushModels', 'skies', 'lightmaps', 'reflectionProbes',
                                      'sun', 'outdoorImage', 'bounds')}
            self._path(f'{base}/world.json').write_text(json.dumps(info, indent=1, default=str))

    # --- the rest ---
    def sounds(self):
        import sound
        aliases = []
        for v in self.views:
            aliases += sound.aliases(v)
            for name, h in sound.loaded_sounds(v):
                if not name.startswith(','):
                    s = sound.loaded(v, h)
                    if s['data']:
                        self._path(f'sounds/{safe(name)}').with_suffix('.wav').write_bytes(sound.to_wav(s))
        self._path('sounds/aliases.json').write_text(json.dumps(aliases, indent=1, default=str))

    def cards(self):
        import cards
        import image
        if self.backing.build != 'iw5mp_ship':
            print('  single player has no calling cards')
            return
        c = cards.Cards(self.views)
        out = c.read()
        self._path('cards/cards.json').write_text(json.dumps(out, indent=1))
        for kind, rows in out.items():
            for e in rows:
                cm = c.color_map(e['material']) if e.get('material') else None
                if cm:
                    image.to_png(self.images.read(*cm), self._path(f'cards/{kind}/{safe(e["id"])}.png'))

    def tables(self):
        import stringtable
        for v in self.views:
            for name, h in stringtable.tables(v):
                self._path(f'tables/{safe(name)}').write_text(stringtable.to_csv(stringtable.read(v, h)))

    def raw(self):
        import rawdata
        loc = {}
        for v in self.views:
            for k, n, h, st in v.assets('rawfile'):
                name, data = rawdata.rawfile(v, h)
                self._path(f'raw/{safe(name)}').write_bytes(data)
            for k, n, h, st in v.assets('scriptfile'):
                name, buf, bc = rawdata.scriptfile(v, h)
                self._path(f'scripts/{safe(name)}').write_bytes(buf)
                self._path(f'scripts/{safe(name)}.bytecode').write_bytes(bc)
            loc.update(rawdata.localize(v))
        self._path('localize.json').write_text(json.dumps(loc, indent=1, ensure_ascii=False))


def main():
    import argparse
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('exe')
    ap.add_argument('zones', help='the zone folder (zone/english)')
    ap.add_argument('install', help='the install folder or URL (for main/*.iwd)')
    ap.add_argument('--out', required=True)
    ap.add_argument('--map', action='append', default=[])
    ap.add_argument('--only')
    ap.add_argument('--dds', action='store_true')
    a = ap.parse_args()
    sys.path.insert(0, str(Path(__file__).resolve().parent / 'loaders'))
    import stand_ins
    names = list(STARTUP_SP if stand_ins.build_of(Path(a.exe).read_bytes()) == 'iw5sp_ship' else STARTUP)
    for m in a.map:
        names += [f'{m}_load', m]
    zones = [Path(a.zones) / f'{n}.ff' for n in names if (Path(a.zones) / f'{n}.ff').exists()]
    e = Exporter(a.exe, zones, a.install, a.out, a.dds)
    for kind in (a.only.split(',') if a.only else KINDS):
        print(f'exporting {kind}', flush=True)
        getattr(e, kind)()


if __name__ == '__main__':
    main()
