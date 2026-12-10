#!/usr/bin/env python3
"""Materials as a neutral description: the reference reader the Forge importer ports (docs/assets/materials.md has
every rule and the code it comes from).

    python3 tools/assets/material.py <iw5mp_ship exe> <zone.ff> [--name mc/mtl_x] [--check]

`read(view, header)` gives {name, techset, sortKey, gameFlags, surfaceTypeBits, textures, constants, techniques}:

- textures: name (from the hash: `TEXTURE_NAMES`), semantic, sampler (filter, mip, clamp U/V/W), and the image's
  name (a water map's image and its parameters for semantic 11);
- constants: name (the 12 stored characters; the full name when `CONSTANT_NAMES` has it), the four floats;
- techniques, by type (`TECHNIQUES`): the technique's name, its render state decoded (`state_bits`), and per pass
  the vertex and pixel shaders' names and their arguments (`ARG_TYPES`), with the texture or constant each
  material argument reads.

A material whose name starts with ',' is a stub resolved by name from another zone (DB_LinkXAssetEntry).
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / 'loaders'))


def name_hash(name):
    """The hash MaterialTextureDef.nameHash and MaterialConstantDef.nameHash hold: hash = (c | 0x20) ^ hash * 33 over
    the bytes, from 0 (R_HashString; the renderer compares an argument's u.nameHash with them, 1401FC080). The OR
    makes it ignore case."""
    h = 0
    for c in name.encode('latin-1'):
        h = ((c | 0x20) ^ (h * 33)) & 0xFFFFFFFF
    return h


# The names behind the texture hashes: the shaders' sampler names (their constant tables, e.g. colorMapSampler) with
# "Sampler" left out, as the material compiler hashed them. tests/assets/test_materials.py checks that these cover
# every texture of every material in all 43 zones and agree with the stored first and last characters.
TEXTURE_NAMES = ['colorMap', 'colorMap2', 'detailMap', 'dustMap', 'heatmap', 'normalMap', 'oceanDetailNormalMap',
                 'oceanDisplacementMap', 'oceanEnvMap', 'oceanFoamMap', 'oceanHeightNormalMap', 'specularMap']
TEXTURE_NAME = {name_hash(n): n for n in TEXTURE_NAMES}

# MaterialTechniqueType, the index into MaterialTechniqueSet.techniques and Material.stateBitsEntry: the Xbox 360
# PDB's enum (37 types) with the PC's instanced lit techniques (16, after LIT_OMNI_SHADOW_DFOG) and
# DEBUG_BUMPMAP_INSTANCED (last): 54, the Store's count. The technique names in the zones agree: 25-40 are the
# "lp_i_..." ones, 41-43 "l_spot"/"l_omni"/"l_spot_shad", 49 "wireframe_solid", 51 "thermal", 53 "debug_bumpmap_i".
_LIT = ['lit', 'lit_dfog', 'lit_sun', 'lit_sun_dfog', 'lit_sun_shadow', 'lit_sun_shadow_dfog', 'lit_spot',
        'lit_spot_dfog', 'lit_spot_shadow', 'lit_spot_shadow_dfog', 'lit_spot_shadow_cucoloris',
        'lit_spot_shadow_cucoloris_dfog', 'lit_omni', 'lit_omni_dfog', 'lit_omni_shadow', 'lit_omni_shadow_dfog']
TECHNIQUES = (['depth_prepass', 'build_float_z', 'build_shadowmap_depth', 'build_shadowmap_color', 'unlit', 'emissive',
               'emissive_dfog', 'emissive_shadow', 'emissive_shadow_dfog'] + _LIT
              + [n.replace('lit', 'lit_instanced', 1) for n in _LIT]
              + ['light_spot', 'light_omni', 'light_spot_shadow', 'light_spot_shadow_cucoloris', 'fakelight_normal',
                 'fakelight_view', 'sunlight_preview', 'case_texture', 'wireframe_solid', 'wireframe_shaded',
                 'thermal', 'debug_bumpmap', 'debug_bumpmap_instanced'])
assert len(TECHNIQUES) == 54

# MaterialShaderArgument.type, from how the renderer sets each (1401FC080 for vertex shaders, 1401FBD00 for pixel
# shaders): 0 a material constant (looked up by nameHash in constantTable), 1 a literal (u points at 4 floats),
# 2/3 a material texture for the vertex/pixel shader (by nameHash in textureTable), 4 a code constant, 5 a code
# texture, 6 a code constant for the pixel shader (rowCount rows from index), 7 a material constant, 8 a literal.
ARG_TYPES = ['material_vertex_const', 'literal_vertex_const', 'material_vertex_sampler', 'material_pixel_sampler',
             'code_vertex_const', 'code_pixel_sampler', 'code_pixel_const', 'material_pixel_const',
             'literal_pixel_const']

# MaterialTextureDef.semantic (the 360 PDB's TS_*; 11 is a water map, loaded as water_t by 1400FAB90)
SEMANTICS = {0: '2d', 1: 'function', 2: 'color_map', 3: 'detail_map', 4: 'unused_2', 5: 'normal_map', 6: 'unused_3',
             7: 'unused_4', 8: 'specular_map', 9: 'unused_5', 10: 'unused_6', 11: 'water_map'}

# 140200340 (R_SetState): the Direct3D 9 values each field of the state bits is looked up in
BLEND = ['disabled', 'zero', 'one', 'src_color', 'inv_src_color', 'src_alpha', 'inv_src_alpha', 'dest_alpha',
         'inv_dest_alpha', 'dest_color', 'inv_dest_color', 'disabled', 'disabled', 'zero', 'one', 'src_color']
BLEND_OP = ['disabled', 'add', 'subtract', 'rev_subtract', 'min', 'max', 'd3d_8', 'subtract']     # 1404995A0
CULL = [None, 'none', 'back', 'front']               # 140499560: D3DCULL 1 none, 3 CCW (back), 2 CW (front)
DEPTH_TEST = ['always', 'less', 'equal', 'less_equal']   # 1404995B8
STENCIL_OP = ['keep', 'zero', 'replace', 'incr_sat', 'decr_sat', 'invert', 'incr', 'decr']   # 1404995C8
STENCIL_FUNC = ['never', 'less', 'equal', 'less_equal', 'greater', 'not_equal', 'greater_equal', 'always']
ALPHA_TEST = {0x1000: ('greater', 0), 0x2000: ('less', 128), 0x3000: ('greater_equal', 128)}   # 1401FE9A0


def state_bits(b0, b1):
    """GfxStateBits.loadBits decoded the way R_SetState (140200340) and its incremental form (1401FE9A0) program
    Direct3D 9."""
    out = {'color_write_rgb': bool(b0 & 0x8000000), 'color_write_alpha': bool(b0 & 0x10000000),
           'cull': CULL[(b0 >> 14) & 3], 'wireframe': bool(b0 & 0x80000000), 'srgb_write': bool(b0 & 0x40000000)}
    out['alpha_test'] = None if b0 & 0x800 else ALPHA_TEST.get(b0 & 0x3000)
    if b0 & 0x700:
        out['blend'] = {'op': BLEND_OP[(b0 >> 8) & 7], 'src': BLEND[b0 & 0xF], 'dst': BLEND[(b0 >> 4) & 0xF],
                        'op_alpha': BLEND_OP[(b0 >> 24) & 7], 'src_alpha': BLEND[(b0 >> 16) & 0xF],
                        'dst_alpha': BLEND[(b0 >> 20) & 0xF]}
    else:
        out['blend'] = None
    out['depth_write'] = bool(b1 & 1)
    out['depth_test'] = None if b1 & 2 else DEPTH_TEST[(b1 >> 2) & 3]
    out['polygon_offset'] = (b1 >> 4) & 3      # 1401FF6E0: 0-2 scale the depth bias; 3 leaves it unchanged
    if b1 & 0x40:
        front = (b1 >> 8) & 0x1FF, (b1 >> 17) & 7
        two_sided = bool(b1 & 0x80)
        back = ((b1 >> 20) & 0x1FF, b1 >> 29) if two_sided else front

        def side(ops, func):
            return {'pass': STENCIL_OP[ops & 7], 'fail': STENCIL_OP[(ops >> 3) & 7],
                    'zfail': STENCIL_OP[(ops >> 6) & 7], 'func': STENCIL_FUNC[func]}
        out['stencil'] = {'front': side(*front), 'back': side(*back), 'two_sided': two_sided}
    else:
        out['stencil'] = None
    return out


def sampler(s):
    """MaterialTextureDef.samplerState as the renderer sets the sampler (140200BD0, table built by 140200C70): the
    filter (s & 7: 1 nearest, 2 linear, 3 and 4 anisotropic, at least 2x and 4x), the mip filter ((s >> 3) & 3:
    0 none, 1 nearest, 2 linear), and clamping per axis (0x20 U, 0x40 V, 0x80 W; wrapping otherwise)."""
    return {'filter': {1: 'nearest', 2: 'linear', 3: 'aniso2x', 4: 'aniso4x'}.get(s & 7, f'filter_{s & 7}'),
            'mip': {0: 'none', 1: 'nearest', 2: 'linear'}.get((s >> 3) & 3, 'none'),
            'clamp_u': bool(s & 0x20), 'clamp_v': bool(s & 0x40), 'clamp_w': bool(s & 0x80)}


def _list(v):
    if v is None:
        return []
    return v if isinstance(v, list) else [v]


def _name(x):
    """An asset reference's name ({"asset", "name"}) or an inline asset's."""
    if isinstance(x, dict):
        return x.get('name')
    return None


class Techsets:
    """Technique sets by name over loaded zones, for a material whose set is a stub (',name': DB_LinkXAssetEntry
    resolves it to the set of that name another zone loaded, usually common_mp)."""

    def __init__(self, views=()):
        self.by_name = {}
        for v in views:
            for t, h in v.z.linked:
                if t == 9:
                    n = v.asset_name('techset', h)
                    if n and not n.startswith(','):
                        self.by_name.setdefault(n, (v, h))

    def get(self, name):
        found = self.by_name.get(name)
        return found[0].asset('techset', found[1], 3) if found else None


def read(view, header, techsets=None):
    """techsets: a Techsets over the other zones loaded with this one, to resolve a stub technique set."""
    m = view.asset('material', header, 4)
    info = m['info']
    if (info['name'] or '').startswith(','):
        return {'name': info['name'], 'stub': True}
    out = {'name': info['name'], 'sortKey': info['sortKey'], 'gameFlags': info['gameFlags'],
           'surfaceTypeBits': info['surfaceTypeBits'], 'stateFlags': m['stateFlags'],
           'cameraRegion': m['cameraRegion'], 'textureAtlas': [info['textureAtlasRowCount'],
                                                                info['textureAtlasColumnCount']]}
    # the technique set is a linked asset: the view gives its name; read it from this zone, or for a stub (',name')
    # from the zones `techsets` covers
    ref = _name(m['techniqueSet'])
    out['techset'] = ref.lstrip(',') if ref else None
    ts = None
    if ref:
        if ref.startswith(','):
            ts = techsets.get(ref[1:]) if techsets else None
        else:
            if not hasattr(view, 'techsets'):
                view.techsets = Techsets([view])
            ts = view.techsets.get(ref)
        if ts is None:
            out['techset_missing'] = True
    textures = []
    for t in _list(m['textureTable']):
        e = {'name': TEXTURE_NAME.get(t['nameHash']), 'nameHash': t['nameHash'],
             'nameStart': chr(t['nameStart'] & 0xFF), 'nameEnd': chr(t['nameEnd'] & 0xFF),
             'semantic': SEMANTICS.get(t['semantic'], t['semantic']), 'sampler': sampler(t['samplerState'])}
        u = t['u']
        if t['semantic'] == 11:
            e['water'] = u if not isinstance(u, dict) or 'image' not in u else dict(u, image=_name(u['image']))
            e['image'] = _name(u.get('image')) if isinstance(u, dict) else None
        else:
            e['image'] = _name(u)
        textures.append(e)
    out['textures'] = textures
    out['constants'] = [{'name': c['name'], 'nameHash': c['nameHash'], 'value': c['literal']}
                        for c in _list(m['constantTable'])]
    states = _list(m['stateBitsTable'])
    techniques = {}
    tq_list = ts.get('techniques') if isinstance(ts, dict) and 'techniques' in ts else None
    for i, kind in enumerate(TECHNIQUES):
        sb = m['stateBitsEntry'][i]
        tq = tq_list[i] if tq_list else None
        if sb == 0xFF:
            continue            # no technique of this type (the material compiler's 0xFF)
        e = {'state': state_bits(*states[sb]['loadBits'])}
        if isinstance(tq, dict) and 'passArray' in tq:
            e['name'] = tq['name']
            e['flags'] = tq['flags']
            e['passes'] = [_pass(p, out) for p in tq['passArray']]
        techniques[kind] = e
    out['techniques'] = techniques
    return out


def _pass(p, mat):
    args = []
    for a in _list(p['args']):
        t = a['type']
        e = {'type': ARG_TYPES[t] if t < len(ARG_TYPES) else t, 'dest': a['dest']}
        u = a['u']
        if t in (1, 8):
            e['value'] = u.get('literalConst')
        elif t in (2, 3):
            h = u['value']
            e['texture'] = next((x['name'] or f'{h:08X}' for x in mat['textures'] if x['nameHash'] == h), f'{h:08X}')
        elif t in (0, 7):
            h = u['value']
            e['constant'] = next((c['name'] for c in mat['constants'] if c['nameHash'] == h), f'{h:08X}')
        elif t in (4, 6):
            v = u['value']
            e['code_const'] = {'index': v & 0xFFFF, 'firstRow': (v >> 16) & 0xFF, 'rowCount': v >> 24}
        else:
            e['code_sampler'] = u['value']
        args.append(e)
    return {'vertexShader': _name(p['vertexShader']), 'pixelShader': _name(p['pixelShader']),
            'vertexDecl': _name(p['vertexDecl']), 'perPrimArgCount': p['perPrimArgCount'],
            'perObjArgCount': p['perObjArgCount'], 'stableArgCount': p['stableArgCount'], 'args': args}


def materials(view):
    """(name, header) of every material the zone links, once each."""
    seen = set()
    for t, h in view.z.linked:
        if t == 5 and h not in seen:
            seen.add(h)
            yield view.asset_name('material', h), h


def main():
    import argparse
    import json
    import fastfile
    import load
    from view import View
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('exe')
    ap.add_argument('zone')
    ap.add_argument('--name')
    a = ap.parse_args()
    with open(a.zone, 'rb') as f:
        _, data = fastfile.read_zone(f.read(), Path(a.zone).stem)
    v = View(load.ZoneLoad(data, load.image(a.exe)).run())
    for name, h in materials(v):
        if a.name and name != a.name:
            continue
        print(json.dumps(read(v, h), default=str))


if __name__ == '__main__':
    main()
