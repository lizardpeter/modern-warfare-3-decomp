#!/usr/bin/env python3
"""Named views of loaded Store assets: the memory the loaders filled, read through the Xbox 360 PDB's types at their
x64 offsets (layout.py). The memory comes from the Store exe's own loaders in the emulator (tests/assets/zone_emu.py,
--emu) or from the translated loaders (tools/assets/loaders/load.py).

    python3 tools/assets/view.py <iw5mp_ship.exe> <zone.ff> [--emu] [--type weapon] [--name iw5_m4_mp] [--depth N]

prints JSON, one object per asset. Pointers are followed as the loaders laid the data out:

- how many elements a pointer points at comes from what the loaders loaded for that very field (ZoneLoad.
  field_sizes: the size of the Load_Stream that followed the store of the field's new value), over the element
  size; for a pointer the loaders did not load (an alias into earlier data), from the allocation holding it. The
  layouts are checked against it: a size that is not a whole number of elements means the predicted layout is
  wrong, and is reported (View.mismatches).
- a pointer to another asset's header becomes {"asset": type, "name": name}; an asset the zone only names
  (DB_FindXAssetHeader's placeholder) gets "missing": true.
- data reached a second time becomes {"ref": "<hex address>"}; `void *` data becomes {"blob": address, "size": n}
  (View.blob gives the bytes).
"""
import bisect
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / 'loaders'))
from layout import Layouts  # noqa: E402
from zone import ASSET_TYPES  # noqa: E402

# The struct each asset type's header points at (XAssetHeader's members in the Xbox 360 PDB, XAssetType order)
HEADER_STRUCTS = {
    'physpreset': 'PhysPreset', 'phys_collmap': 'PhysCollmap', 'xanim': 'XAnimParts', 'xmodelsurfs': 'XModelSurfs',
    'xmodel': 'XModel', 'material': 'Material', 'pixelshader': 'MaterialPixelShader',
    'vertexshader': 'MaterialVertexShader', 'vertexdecl': 'MaterialVertexDeclaration',
    'techset': 'MaterialTechniqueSet', 'image': 'GfxImage', 'sound': 'snd_alias_list_t', 'sndcurve': 'SndCurve',
    'loaded_sound': 'LoadedSound', 'col_map_mp': 'clipMap_t', 'com_map': 'ComWorld', 'glass_map': 'GlassWorld',
    'aipaths': 'PathData', 'vehicle_track': 'VehicleTrack', 'map_ents': 'MapEnts', 'fx_map': 'FxWorld',
    'gfx_map': 'GfxWorld', 'lightdef': 'GfxLightDef', 'font': 'Font_s', 'menufile': 'MenuList', 'menu': 'menuDef_t',
    'localize': 'LocalizeEntry', 'attachment': 'WeaponAttachment', 'weapon': 'WeaponCompleteDef', 'fx': 'FxEffectDef',
    'impactfx': 'FxImpactTable', 'surfacefx': 'SurfaceFxTable', 'rawfile': 'RawFile', 'scriptfile': 'ScriptFile',
    'stringtable': 'StringTable', 'leaderboarddef': 'LeaderboardDef', 'structureddatadef': 'StructuredDataDefSet',
    'tracer': 'TracerDef', 'vehicle': 'VehicleDef', 'addon_map_ents': 'AddonMapEnts',
}


def type_name(t):
    k = t[0]
    if k == 'int':
        return f"{'' if t[2] else 'u'}int{8 * t[1]}"
    if k == 'float':
        return 'float' if t[1] == 4 else 'double'
    if k == 'ptr':
        return type_name(t[1]) + '*'
    if k == 'array':
        return f'{type_name(t[1])}[{t[2]}]'
    if k in ('struct', 'enum'):
        return t[1]
    return k


class View:
    def __init__(self, zone, layouts=None):
        self.z, self.L = zone, layouts or Layouts()
        # the build whose loaders read the zone (load.ZoneLoad.build; zone_emu's stand-ins carry it too)
        self.build = getattr(zone, 'build', None) or getattr(getattr(zone, 'S', None), 'BUILD', 'iw5mp_ship')
        self.mem = zone.mem
        self.starts = sorted(zone.allocations)
        self.headers = {}             # every header the loaders linked, nested ones included (their pool copies)
        self.list_assets = getattr(zone, 'list_assets', None) or zone.assets
        for t, h in zone.linked:
            self.headers.setdefault(h, ASSET_TYPES[t])
        self.placeholders = {h: (ASSET_TYPES[t], name if isinstance(name, str) else name.decode('latin-1'))
                             for (t, name), h in zip(zone.missing, zone.missing_headers)}
        self.mismatches = {}      # (struct, field) -> [allocation size, element size]
        self.inline_limit = 1 << 16   # arrays larger than this many bytes are described, not read
        self.seen = set()

    # --- memory ---
    def rd(self, a, n):
        return self.mem.read(a, n)

    def u64(self, a):
        return struct.unpack('<Q', self.rd(a, 8))[0]

    def cstr(self, a):
        return self.z._cstr(a).decode('latin-1')

    def blob(self, a, n):
        return self.rd(a, n)

    def allocation(self, p):
        i = bisect.bisect_right(self.starts, p) - 1
        if i < 0:
            return None
        s = self.starts[i]
        size, _ = self.z.allocations[s]
        return (s, size) if p < s + size else None

    # --- assets ---
    def assets(self, kind=None, name=None):
        for t, h in self.list_assets:
            k = ASSET_TYPES[t]
            if kind and k != kind:
                continue
            st = HEADER_STRUCTS.get(k)
            n = self.asset_name(k, h)
            if name and n != name:
                continue
            yield k, n, h, st

    def asset_name(self, kind, h):
        """The asset's name where DB_GetXAssetName (1400F4750) reads it: each type's handler reads one pointer field
        of the header (stand_ins.name_offsets)."""
        if not h or kind not in HEADER_STRUCTS:
            return None
        if getattr(self.z, 'name_at', None) is not None:
            off = self.z.name_at[ASSET_TYPES.index(kind)]
            if off is None:
                return None
            p = self.u64(h + off)
            return self.cstr(p) if p else None
        name, a = HEADER_STRUCTS[kind], h
        for _ in range(4):
            s = self.L.struct(name)
            if not s.fields:
                return None
            f = next((f for f in s.fields if f.type == ('ptr', ('int', 1, True))), None)
            if f is not None:
                p = self.u64(a + f.offset)
                return self.cstr(p) if p else None
            first = s.fields[0]
            if first.type[0] != 'struct' or first.offset != 0:
                return None
            name = first.type[1]
        return None

    def asset(self, kind, h, depth=64):
        self.seen = {(h, ('struct', HEADER_STRUCTS[kind]))}
        return self.value(('struct', HEADER_STRUCTS[kind]), h, depth, root=True)

    # --- values ---
    def elements(self, t, p, n, depth=64):
        """The n elements of type t at p (for an array the views describe instead of reading)."""
        es = self.L.sizeof(t)
        for i in range(n):
            yield self.value(t, p + i * es, depth)

    def value(self, t, a, depth, root=False, owner=None):
        k = t[0]
        if k == 'int':
            return int.from_bytes(self.rd(a, t[1]), 'little', signed=t[2])
        if k == 'enum':
            return int.from_bytes(self.rd(a, t[2]), 'little', signed=True)
        if k == 'bool':
            return self.rd(a, 1)[0] != 0
        if k == 'float':
            return struct.unpack('<f' if t[1] == 4 else '<d', self.rd(a, t[1]))[0]
        if k == 'array':
            es = self.L.sizeof(t[1])
            if t[1] == ('int', 1, True):           # char[n]: a string
                raw = self.rd(a, t[2])
                return raw.split(b'\0', 1)[0].decode('latin-1')
            return [self.value(t[1], a + i * es, depth, owner=owner) for i in range(t[2])]
        if k == 'struct':
            return self.struct(t[1], a, depth)
        if k == 'ptr':
            return self.pointer(t[1], self.u64(a), depth, owner, a)
        return None

    def struct(self, name, a, depth):
        special = SPECIAL.get(name)
        if special is not None:
            return special(self, a, depth)
        if name not in self.L.raw:
            return {'bytes': self.rd(a, self.L.sizeof(('struct', name))).hex()}
        return self.plain_struct(name, a, depth)

    def plain_struct(self, name, a, depth, skip=()):
        s = self.L.struct(name)
        if not s.fields:
            return {'bytes': self.rd(a, s.size).hex(), 'layout': 'unknown'}
        if s.kind == 'union':
            whole = [f for f in s.fields if f.offset == 0 and self.L.sizeof(f.type) == s.size]
            f = (whole or s.fields)[0]
            return self.value(f.type, a + f.offset, depth, owner=(name, f.name))
        out, done = {}, set()
        for f in s.fields:
            if f.name in skip:
                continue
            if f.bits:
                word = int.from_bytes(self.rd(a + f.offset, 4), 'little')
                out[f.name] = (word >> f.bits[0]) & ((1 << f.bits[1]) - 1)
                continue
            if f.offset in done and f.type[0] == 'ptr':
                continue                            # an anonymous union's other name for the same pointer
            done.add(f.offset)
            out[f.name] = self.value(f.type, a + f.offset, depth, owner=(name, f.name))
        return out

    def pointer(self, t, p, depth, owner, at=None):
        if p == 0:
            return None
        if t == ('int', 1, True):
            return self.cstr(p)
        if p in self.headers:
            kind = self.headers[p]
            return {'asset': kind, 'name': self.asset_name(kind, p)}
        if p in self.placeholders:
            kind, name = self.placeholders[p]
            return {'asset': kind, 'name': name, 'missing': True}
        # how much the loaders loaded for this field; else the allocation that starts or holds p
        size = self.z.field_sizes.get(at)
        if size is None:
            al = self.allocation(p)
            if al is None:
                return {'unresolved': f'{p:X}'}
            size = al[0] + al[1] - p
            exact = False          # an alias: the count is a guess, so it checks nothing
        else:
            exact = True
        if size == 0:
            return []               # an empty array: its pointer is just where the stream was
        es = self.L.sizeof(t)
        # data reached a second time is a reference; keyed by type too, since a struct and its first field share
        # an address
        key = (p, t)
        if key in self.seen:
            return {'ref': f'{p:X}'}
        self.seen.add(key)
        if t[0] == 'void' or t == ('int', 1, False) and size > 4096:
            return {'blob': f'{p:X}', 'size': size}
        if es == 0:
            return {'blob': f'{p:X}', 'size': size, 'type': str(t)}
        n = size // es
        if exact and size % es and owner:
            self.mismatches.setdefault(owner, [size, es])
        if depth <= 0 or n * es > self.inline_limit:
            # large arrays (vertices, indices, lightmaps) stay in memory: View.elements(t, p, n) reads them
            return {'at': f'{p:X}', 'count': n, 'type': type_name(t)}
        if n == 1:
            return self.value(t, p, depth - 1, owner=owner)
        return [self.value(t, p + i * es, depth - 1, owner=owner) for i in range(n)]


# Structs with a union whose member another field chooses, or a variable-length tail, read the way their Store
# loaders read them.
def material_technique(v, a, depth):
    """MaterialTechnique: the header, then passCount passes of MaterialPass right after it (1400FB340)."""
    out = v.plain_struct('MaterialTechnique', a, depth, skip={'passArray'})
    es = v.L.sizeof(('struct', 'MaterialPass'))
    out['passArray'] = [v.struct('MaterialPass', a + 0x10 + i * es, depth) for i in range(out['passCount'])]
    return out


def shader_argument(v, a, depth):
    """MaterialShaderArgument: type 1 or 8 points at a 16-byte literal (1400FAFF0); any other type keeps a value in
    the union, read as its first 4 bytes."""
    out = v.plain_struct('MaterialShaderArgument', a, depth, skip={'u'})
    if out['type'] in (1, 8):
        p = v.u64(a + 8)
        out['u'] = {'literalConst': list(struct.unpack('<4f', v.rd(p, 16))) if p else None}
    else:
        out['u'] = {'value': struct.unpack('<I', v.rd(a + 8, 4))[0]}
    return out


def texture_def(v, a, depth):
    """MaterialTextureDef: semantic 11 is a water map (Load_water_t 140105D30), anything else an image (1400FAB90)."""
    out = v.plain_struct('MaterialTextureDef', a, depth, skip={'u'})
    t = ('struct', 'water_t') if out['semantic'] == 11 else ('struct', 'GfxImage')
    out['u'] = v.pointer(t, v.u64(a + 8), depth, ('MaterialTextureDef', 'u'), a + 8)
    return out


def sound_file(v, a, depth):
    """SoundFile: type 1 is a loaded sound, anything else a streamed one (1400FCD40)."""
    out = v.plain_struct('SoundFile', a, depth, skip={'u'})
    if out['type'] == 1:
        out['u'] = {'loadSnd': v.pointer(('struct', 'LoadedSound'), v.u64(a + 8), depth, ('SoundFile', 'u'), a + 8)}
    else:
        out['u'] = {'streamSnd': v.struct('StreamedSound', a + 8, depth)}
    return out


def _ints(v, a, n, width, signed=False):
    fmt = {1: 'b', 2: 'h', 4: 'i'}[width]
    fmt = fmt if signed else fmt.upper()
    return list(struct.unpack(f'<{n}{fmt}', v.rd(a, n * width))) if a and n else []


def _anim_track(v, a, numframes, frame_bytes, frame_width, small=None):
    """One delta track (140101720's three kinds, 140101860, 140101900, 140101C80). Header 8 bytes: size (u16) at +0
    (for translations smallTrans, u8, at +2). size 0: one frame inline at +8. Otherwise the data at +8: for
    translations mins[3] and size[3] first (+8, +0x14); then the frame pointer, then size + 1 indices (bytes when the
    animation has fewer than 256 frames, else u16) right after it; the frames, size + 1 of them, where the pointer
    points."""
    if not a:
        return None
    size = struct.unpack('<H', v.rd(a, 2))[0]
    out = {'size': size}
    u = a + 8
    width = 1 if numframes < 0x100 else 2
    if small is not None:
        small_trans = v.rd(a + 2, 1)[0]
        out['smallTrans'] = small_trans
        if size == 0:
            out['frame0'] = list(struct.unpack('<3f', v.rd(u, 12)))
            return out
        out['mins'] = list(struct.unpack('<3f', v.rd(u, 12)))
        out['size3'] = list(struct.unpack('<3f', v.rd(u + 12, 12)))
        ptr_at = u + 0x18
        fw = 1 if small_trans else 2
        out['frames'] = _ints(v, v.u64(ptr_at), 3 * (size + 1), fw)
    else:
        if size == 0:
            out['frame0'] = _ints(v, u, frame_bytes // frame_width, frame_width, True)
            return out
        ptr_at = u
        out['frames'] = _ints(v, v.u64(ptr_at), (size + 1) * frame_bytes // frame_width, frame_width, True)
    out['indices'] = _ints(v, ptr_at + 8, size + 1, width)
    return out


def xanim_parts(v, a, depth):
    """XAnimParts: indices are bytes when numframes < 256, else u16 (140101BE0); the delta part's tracks
    (140101720) are variable-length (_anim_track)."""
    out = v.plain_struct('XAnimParts', a, depth, skip={'indices', 'deltaPart'})
    n = out['numframes']
    p = v.u64(a + 0x70)
    out['indices'] = _ints(v, p, out['indexCount'], 1 if n < 0x100 else 2) if p else None
    d = v.u64(a + 0x80)
    if d:
        out['deltaPart'] = {
            'trans': _anim_track(v, v.u64(d), n, 12, 4, small=True),
            'quat2': _anim_track(v, v.u64(d + 8), n, 4, 2),
            'quat': _anim_track(v, v.u64(d + 0x10), n, 8, 2),
        }
    else:
        out['deltaPart'] = None
    return out


def _fx_visual(v, elem_type, a, depth, owner):
    """One FxElemVisuals by the element type, as 1400F74D0 loads it: 7 a model, 12 an effect named by a string
    (14010F1E0 resolves it), 10 a sound alias name, 9 a light, 8 nothing, anything else a material."""
    p = v.u64(a)
    if elem_type == 8:
        return None
    if elem_type in (10, 12):
        return {'effect' if elem_type == 12 else 'soundName': v.cstr(p) if p else None}
    kind = {7: ('struct', 'XModel'), 9: ('struct', 'GfxLightDef')}.get(elem_type, ('struct', 'Material'))
    return v.pointer(kind, p, depth, owner, a)


def fx_elem_def(v, a, depth):
    """FxElemDef: visuals (+0xC8) by elemType (+0xB0) and visualCount (+0xB1) as 1400F7260 loads them: type 11
    (marks) is visualCount pairs of materials; otherwise one visual in place when visualCount < 2, else an array of
    visualCount. extended (+0x110) by elemType as 1400F73D0 loads it: 3 a trail, 6 a spark fountain (0x34 bytes),
    9 a spot light (0x18)."""
    out = v.plain_struct('FxElemDef', a, depth, skip={'visuals', 'extended'})
    t, n = out['elemType'], out['visualCount']
    at = a + 0xC8
    owner = ('FxElemDef', 'visuals')
    if t == 11:
        out['visuals'] = v.pointer(('struct', 'FxElemMarkVisuals'), v.u64(at), depth, owner, at)
    elif n < 2:
        out['visuals'] = _fx_visual(v, t, at, depth, owner)
    else:
        p = v.u64(at)
        out['visuals'] = None if not p else [_fx_visual(v, t, p + 8 * i, depth, owner) for i in range(n)]
    ext = {3: ('trailDef', 'FxTrailDef'), 6: ('sparkFountainDef', 'FxSparkFountainDef'),
           9: ('spotLightDef', 'FxSpotLightDef')}.get(t)
    p = v.u64(a + 0x110)
    out['extended'] = None if not ext or not p else {
        ext[0]: v.pointer(('struct', ext[1]), p, depth, ('FxElemDef', 'extended'), a + 0x110)}
    return out


# item types whose typeData is an edit field (140104130's mask 0xC74E11 over types below 0x18)
EDIT_FIELD_TYPES = {t for t in range(0x18) if 0xC74E11 >> t & 1}


def item_def(v, a, depth):
    """itemDef_t: typeData (+0x190) by type (+0xC4), as 140104130 loads it: 6 a list box, the edit field types (0x20
    bytes), 12 a multi, 13 an enum dvar name, 20 a news ticker, 21 a text scroll."""
    out = v.plain_struct('itemDef_t', a, depth, skip={'typeData'})
    t, at = out['type'], a + 0x190
    p = v.u64(at)
    owner = ('itemDef_t', 'typeData')
    if t == 13:
        out['typeData'] = {'enumDvarName': v.cstr(p) if p else None}
        return out
    kind = {6: 'listBoxDef_s', 12: 'multiDef_s', 20: 'newsTickerDef_s', 21: 'textScrollDef_s'}.get(t)
    if kind is None and t in EDIT_FIELD_TYPES:
        kind = 'editFieldDef_s'
    out['typeData'] = None if kind is None else {kind: v.pointer(('struct', kind), p, depth, owner, at)}
    return out


def pathnode_tree(v, a, depth):
    """pathnode_tree_t: axis 0 or more splits into two child trees, a negative axis is a leaf whose union holds
    its nodes (nodeCount, then a u16 array): 1401056D0 (single player's 14009EDF0 is the same code: tools/match/parallel.py).
    A child is one tree: loaded where the stream is (-1 in the zone) or, already loaded, an alias (1401112F0), which
    is a reference here rather than the rest of the array it points into."""
    out = v.plain_struct('pathnode_tree_t', a, depth, skip={'u'})
    if out['axis'] >= 0:
        t = ('struct', 'pathnode_tree_t')
        kids = []
        for k in range(2):
            at, p = a + 8 + 8 * k, v.u64(a + 8 + 8 * k)
            if p and at not in v.z.field_sizes:
                kids.append({'ref': f'{p:X}'})
            else:
                kids.append(v.pointer(t, p, depth - 1, ('pathnode_tree_t', 'child'), at))
        out['u'] = {'child': kids}
    else:
        out['u'] = {'s': v.struct('pathnode_tree_nodes_t', a + 8, depth)}
    return out


SPECIAL = {'pathnode_tree_t': pathnode_tree, 'itemDef_t': item_def, 'FxElemDef': fx_elem_def, 'XAnimParts': xanim_parts, 'MaterialTechnique': material_technique, 'MaterialShaderArgument': shader_argument,
           'MaterialTextureDef': texture_def, 'SoundFile': sound_file}


def load_zone(exe, path, emu=False):
    import fastfile
    _, data = fastfile.read_zone(Path(path).read_bytes())
    if emu:
        sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tests' / 'assets'))
        import zone_emu
        z = zone_emu.ZoneEmu(exe, data)
        z.track_fields()
        z.load()
        return z
    import load
    return load.ZoneLoad(data, load.image(exe)).run()


def main():
    import argparse
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('exe')
    ap.add_argument('zone')
    ap.add_argument('--emu', action='store_true', help="the Store exe's own loaders in the emulator")
    ap.add_argument('--type')
    ap.add_argument('--name')
    ap.add_argument('--depth', type=int, default=64)
    a = ap.parse_args()
    v = View(load_zone(a.exe, a.zone, a.emu))
    for kind, name, h, st in v.assets(a.type, a.name):
        if st is None:
            continue
        print(json.dumps({'type': kind, 'name': name, 'data': v.asset(kind, h, a.depth)}, default=str))
    for (s, f), (size, es) in sorted(v.mismatches.items()):
        print(f'layout mismatch: {s}.{f}: allocation of {size} bytes, element {es}', file=sys.stderr)


if __name__ == '__main__':
    main()
