#!/usr/bin/env python3
"""Models (XModel) as a neutral mesh: the reference reader the Forge importer ports (docs/assets/models.md has every
rule and the code it comes from).

    python3 tools/assets/xmodel.py <iw5mp_ship exe> <zone.ff> [--name defaultactor] [--check]

`Model(view, header).read()` gives:

- bones: name, parent (-1 for a root), the local rotation and translation the model stores, and the base pose (model
  space) it stores in baseMat; `base_pose()` rebuilds that from the local values, which `check()` compares.
- lods: the distance and the surfaces each level of detail draws.
- surfaces: material, then per vertex position, normal, tangent, binormal sign, UV, color and skin weights
  [(bone, weight), ...], and the triangles.

The vertex (GfxPackedVertex, 0x20 bytes) as the Store's vertex declaration (140202610, row 1 of the element table
at 1404996F0) feeds it to the shaders and as they decode it (the model vertex shaders, e.g.
lp_sun_fog_tc0n0_dtex_sm3): +0 position (3 floats) and binormal sign (float), +0x10 color (D3DCOLOR: bytes B, G, R,
A), +0x14 texture coordinates (UBYTE4: two 16-bit values decoded as `texcoord`), +0x18 normal and +0x1C tangent
(UBYTE4, decoded as `unit_vec`, the same as the CPU skinning in 1401EB030).

--check runs check() on every model and prints what it measured.
"""
import math
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / 'loaders'))

SKEL_MAT = 0x40          # bytes per bone matrix: vertsBlend and XRigidVertList.boneOffset are byte offsets into them
WEIGHT_SCALE = 1 / 65536  # 1401EB300: w * 1.5258789e-05
QUAT_SCALE = 3.051851e-05  # 140343180: (float)q * 3.051851e-05 (1 / 32767)
VERTEX = 0x20


def unit_vec(packed):
    """A normal or tangent: bytes x, y, z, w; (b - 127) / 127 for each axis, times (w + 192) / 255. The vertex
    shaders' `mad r, v, c9.xxxy, c9.zzzw; mul r.xyz, r.w, r` with c9 = (1/127, 1/255, -1, 192/255); the CPU skinning
    (1401EB030) does the same: (b - 127, ..., w - -192) / (127, 127, 127, 255)."""
    x, y, z, w = packed.to_bytes(4, 'little')
    s = (w + 192) / 255
    return [(x - 127) / 127 * s, (y - 127) / 127 * s, (z - 127) / 127 * s]


def texcoord(h):
    """One 16-bit texture coordinate as the vertex shaders decode it: sign bit 15, exponent bits 10-14, mantissa bits
    0-9, value (-1)^s (1 + m/1024) 2^(e - 15). There is no case for a zero exponent: 0 decodes to 2^-15, not 0
    (the shaders' frc/exp sequence on c10 = (1/1024, 1/32768, 1/4, 1/128), c12 = (32, -2, -15, 1))."""
    s, e, m = h >> 15, (h >> 10) & 31, h & 1023
    return (-1 if s else 1) * (1 + m / 1024) * 2.0 ** (e - 15)


class Reader:
    """Fields of a zone's memory through the Store layouts."""

    def __init__(self, view):
        self.v, self.L = view, view.L

    def field(self, struct_name, name):
        return next(x for x in self.L.struct(struct_name).fields if x.name == name)

    def u(self, struct_name, name, a):
        """A scalar or pointer field's value."""
        f = self.field(struct_name, name)
        if f.type[0] == 'ptr':
            return self.v.u64(a + f.offset)
        return self.v.value(f.type, a + f.offset, 0)

    def at(self, struct_name, name, a):
        return a + self.field(struct_name, name).offset

    def rd(self, a, n):
        return self.v.rd(a, n)


class Surfaces:
    """XModelSurfs assets by name over loaded zones: a model's LOD whose surfaces asset is a stub (',name') draws the
    surfaces of the asset of that name another zone loaded (DB_LinkXAssetEntry resolves the stub; 140110CE0 then
    copies its surfs into the LOD)."""

    def __init__(self, views=()):
        self.by_name = {}
        for v in views:
            for t, h in v.z.linked:
                if t == 3:
                    n = v.asset_name('xmodelsurfs', h)
                    if n and not n.startswith(','):
                        self.by_name.setdefault(n, (v, h))

    def get(self, name):
        return self.by_name.get(name)


class Model:
    def __init__(self, view, header, surfaces=None):
        """surfaces: a Surfaces over the other zones loaded with this one, for LODs whose surfaces are stubs."""
        self.v, self.h = view, header
        self.resolver = surfaces
        self.z = view.z
        self.L = view.L
        self.r = Reader(view)
        f = self._u
        self.name = view.cstr(f('XModel', 'name', header))
        self.num_bones = f('XModel', 'numBones', header)
        self.num_root = f('XModel', 'numRootBones', header)
        self.num_surfs = f('XModel', 'numsurfs', header)
        self.num_lods = f('XModel', 'numLods', header)
        self.scale = f('XModel', 'scale', header)

    def _field(self, struct_name, name):
        return self.r.field(struct_name, name)

    def _u(self, struct_name, name, a):
        return self.r.u(struct_name, name, a)

    def _rd(self, a, n):
        return self.r.rd(a, n)

    # --- bones ---
    def bones(self):
        n, roots = self.num_bones, self.num_root
        X = 'XModel'
        names = self._rd(self._u(X, 'boneNames', self.h), 2 * n) if n else b''
        parents = self._rd(self._u(X, 'parentList', self.h), n - roots) if n > roots else b''
        quats = self._rd(self._u(X, 'quats', self.h), 8 * (n - roots)) if n > roots else b''
        trans = self._rd(self._u(X, 'trans', self.h), 12 * (n - roots)) if n > roots else b''
        base = self._u(X, 'baseMat', self.h)
        out = []
        for i in range(n):
            sid = struct.unpack_from('<H', names, 2 * i)[0]
            name = self.z.script_strings[sid - 1] if 0 < sid <= len(self.z.script_strings) else None
            bone = {'name': name.decode('latin-1') if isinstance(name, bytes) else name}
            if i < roots:
                bone.update(parent=-1, quat=[0.0, 0.0, 0.0, 1.0], trans=[0.0, 0.0, 0.0])
            else:
                k = i - roots
                bone['parent'] = i - parents[k]
                bone['quat'] = [q * QUAT_SCALE for q in struct.unpack_from('<4h', quats, 8 * k)]
                bone['trans'] = list(struct.unpack_from('<3f', trans, 12 * k))
            if base:
                q = struct.unpack('<8f', self._rd(base + 32 * i, 32))
                bone['base_quat'], bone['base_trans'] = list(q[:4]), list(q[4:7])
            out.append(bone)
        return out

    @staticmethod
    def base_pose(bones):
        """The base pose from the local values: each bone's quaternion the parent's times its own, its translation
        the local one rotated by the parent's quaternion (scaled by 2 / |q|^2, the DObjAnimMat transWeight) plus the
        parent's. check() requires it to equal baseMat."""
        mats = []
        for b in bones:
            if b['parent'] < 0:
                mats.append(([0.0, 0.0, 0.0, 1.0], [0.0, 0.0, 0.0], 2.0))
                continue
            (px, py, pz, pw), pt, pwt = mats[b['parent']]
            x, y, z, w = b['quat']
            q = [pw * x + px * w + py * z - y * pz,
                 pw * y - px * z + py * w + x * pz,
                 pw * z + px * y - py * x + w * pz,
                 pw * w - px * x - py * y - z * pz]
            d = sum(c * c for c in q)
            if d <= 0.001:
                q[3], wt = 1.0, 2.0
            else:
                wt = 2.0 / d
            mats.append((q, transform(b['trans'], (px, py, pz, pw), pt, pwt), wt))
        return mats

    # --- surfaces ---
    def lods(self):
        f = self._field('XModel', 'lodInfo')
        es = self.L.sizeof(('struct', 'XModelLodInfo'))
        out = []
        for i in range(self.num_lods):
            a = self.h + f.offset + i * es
            first, count = self._u('XModelLodInfo', 'surfIndex', a), self._u('XModelLodInfo', 'numsurfs', a)
            out.append({'dist': self._u('XModelLodInfo', 'dist', a), 'surfaces': list(range(first, first + count)),
                        'surfs_asset': self.v.asset_name('xmodelsurfs', self._u('XModelLodInfo', 'modelSurfs', a))})
        return out

    def surface_addresses(self):
        """Each surface as (view, address), in model order: LOD i's surfs (XModelLodInfo.surfs, copied from its
        XModelSurfs asset by 140110CE0) hold its numsurfs surfaces, numbered from its surfIndex. For a stub surfaces
        asset, the surfaces of the asset of that name in the other zones (None when no zone given has it)."""
        f = self._field('XModel', 'lodInfo')
        es = self.L.sizeof(('struct', 'XModelLodInfo'))
        ss = self.L.sizeof(('struct', 'XSurface'))
        out = {}
        for i in range(self.num_lods):
            a = self.h + f.offset + i * es
            first, count = self._u('XModelLodInfo', 'surfIndex', a), self._u('XModelLodInfo', 'numsurfs', a)
            view, surfs = self.v, self._u('XModelLodInfo', 'surfs', a)
            if not surfs:
                name = self.v.asset_name('xmodelsurfs', self._u('XModelLodInfo', 'modelSurfs', a)) or ''
                found = self.resolver.get(name.lstrip(',')) if self.resolver and name.startswith(',') else None
                if found:
                    view = found[0]
                    surfs = view.u64(found[1] + self._field('XModelSurfs', 'surfs').offset)
            for k in range(count):
                out[first + k] = (view, surfs + k * ss) if surfs else None
        return [out.get(i) for i in range(self.num_surfs)]

    def materials(self):
        p = self._u('XModel', 'materialHandles', self.h)
        out = []
        for i in range(self.num_surfs):
            m = self.v.u64(p + 8 * i) if p else 0
            out.append(self.v.asset_name('material', m) if m in self.v.headers else None)
        return out

    def surface(self, at, material=None):
        """at: (view, address) from surface_addresses."""
        view, s = at
        r = self.r if view is self.v else Reader(view)
        S = 'XSurface'
        vcount, tcount = r.u(S, 'vertCount', s), r.u(S, 'triCount', s)
        verts = r.u(S, 'verts0', s)
        out = {'material': material, 'vertex_count': vcount, 'positions': [], 'normals': [], 'tangents': [],
               'binormal_sign': [], 'uvs': [], 'colors': []}
        raw = r.rd(verts, VERTEX * vcount) if verts else b''
        for k in range(vcount if verts else 0):
            o = VERTEX * k
            x, y, z, sign = struct.unpack_from('<4f', raw, o)
            out['positions'].append([x, y, z])
            out['binormal_sign'].append(sign)
            cb, cg, cr, ca = raw[o + 0x10:o + 0x14]
            out['colors'].append([cr, cg, cb, ca])
            lo, hi = struct.unpack_from('<2H', raw, o + 0x14)
            out['uvs'].append([texcoord(hi), texcoord(lo)])
            n, t = struct.unpack_from('<2I', raw, o + 0x18)
            out['normals'].append(unit_vec(n))
            out['tangents'].append(unit_vec(t))
        tris = r.u(S, 'triIndices', s)
        idx = struct.unpack(f'<{3 * tcount}H', r.rd(tris, 6 * tcount)) if tris and tcount else ()
        out['triangles'] = [list(idx[j:j + 3]) for j in range(0, len(idx), 3)]
        out['weights'] = weights(r, s, vcount)
        return out


    def read(self):
        mats = self.materials()
        return {'name': self.name, 'scale': self.scale, 'bones': self.bones(), 'lods': self.lods(),
                'surfaces': [self.surface(a, mats[i]) if a else None
                             for i, a in enumerate(self.surface_addresses())]}


def weights(r, s, vcount):
    """Per vertex [(bone, weight), ...] of the surface at s (r: a Reader of its zone). Rigid vertex lists bind each
    list's vertices, in order, to one bone (1401EB030: the bone matrix at the list's boneOffset); otherwise
    vertInfo.vertsBlend holds, in order, vertCount[0] vertices of one bone [b0], vertCount[1] of two [b0, b1, w1]
    (1401EB300), vertCount[2] of three [b0, b1, w1, b2, w2] (1401EB700) and vertCount[3] of four (seven values):
    bones as byte offsets into the 64-byte bone matrices, weights times 1/65536, b0 getting 1 minus the others."""
    S = 'XSurface'
    lists = r.u(S, 'vertListCount', s)
    if lists:
        vl = r.u(S, 'vertList', s)
        es = r.L.sizeof(('struct', 'XRigidVertList'))
        out = []
        for j in range(lists):
            a = vl + j * es
            bone = r.u('XRigidVertList', 'boneOffset', a) // SKEL_MAT
            out += [[(bone, 1.0)]] * r.u('XRigidVertList', 'vertCount', a)
        return out
    vi = r.at(S, 'vertInfo', s)
    counts = list(struct.unpack('<4h', r.rd(vi, 8)))
    blend = r.u('XSurfaceVertexInfo', 'vertsBlend', vi)
    total = counts[0] + 3 * counts[1] + 5 * counts[2] + 7 * counts[3]
    data = struct.unpack(f'<{total}H', r.rd(blend, 2 * total)) if blend and total else ()
    out, p = [], 0
    for extra, n in enumerate(counts):
        for _ in range(n):
            rec = data[p:p + 1 + 2 * extra]
            p += 1 + 2 * extra
            ws = [(rec[1 + 2 * j] // SKEL_MAT, rec[2 + 2 * j] * WEIGHT_SCALE) for j in range(extra)]
            out.append([(rec[0] // SKEL_MAT, 1.0 - sum(w for _, w in ws))] + ws)
    return out


def transform(v, q, t, wt):
    """v rotated by the quaternion q scaled by its transWeight, plus t."""
    x, y, z, w = q
    xw, yw = x * wt, y * wt
    xx, zwz, zz = x * xw, w * z * wt, z * z * wt
    return [v[0] * (1 - (zz + y * yw)) + v[1] * (y * xw - zwz) + v[2] * (w * yw + z * xw) + t[0],
            v[0] * (zwz + y * xw) + v[1] * (1 - (zz + xx)) + v[2] * (z * yw - w * xw) + t[1],
            v[0] * (z * xw - w * yw) + v[1] * (z * yw + w * xw) + v[2] * (1 - (y * yw + xx)) + t[2]]


def check(m, notes=None):
    """What a model must satisfy if the rules above are right: [(problem, detail)]. notes (a list) gets what is
    the data's own: bones whose stored base pose is not what their local values give (the view hands' tag_view sits
    60 units up in baseMat with a zero local translation)."""
    problems = []
    bones = m.bones()
    for i, b in enumerate(bones):
        if b['parent'] >= i:
            problems.append(('parent not before bone', i))
        if b['name'] is None:
            problems.append(('bone without a name', i))
    if bones and 'base_quat' in bones[0]:
        for i, (b, (q, t, _)) in enumerate(zip(bones, Model.base_pose(bones))):
            dq = min(max(abs(a - c) for a, c in zip(q, b['base_quat'])),
                     max(abs(a + c) for a, c in zip(q, b['base_quat'])))
            dt = max(abs(a - c) for a, c in zip(t, b['base_trans']))
            if dq > 1e-3 or dt > 1e-2 * max(1.0, max(abs(c) for c in t)):
                if notes is not None:
                    notes.append(('base pose differs from baseMat', (b['name'], dq, dt)))
                break
    mats = m.materials()
    for i, a in enumerate(m.surface_addresses()):
        if a is None:
            problems.append(('surface not loaded (a stub surfaces asset no zone given has)', i))
            continue
        s = m.surface(a, mats[i])
        n = s['vertex_count']
        if len(s['weights']) != n:
            problems.append(('weights for a different vertex count', (i, len(s['weights']), n)))
        for ws in s['weights']:
            if any(not 0 <= bone < max(m.num_bones, 1) for bone, _ in ws) or ws[0][1] < -1e-6:
                problems.append(('bad weight', (i, ws)))
                break
        if any(c >= n for t in s['triangles'] for c in t):
            problems.append(('index past the vertices', i))
        for nv in s['normals']:
            if abs(math.sqrt(sum(c * c for c in nv)) - 1) > 0.02:
                problems.append(('normal not unit', (i, nv)))
                break
        for uv in s['uvs']:
            if any(not math.isfinite(c) or abs(c) > 1e4 for c in uv):
                problems.append(('texture coordinate out of range', (i, uv)))
                break
    return problems


def models(view):
    """(name, header) of every model the zone links, once each."""
    seen = set()
    for t, h in view.z.linked:
        if t == 4 and h not in seen:
            seen.add(h)
            yield view.asset_name('xmodel', h), h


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
    ap.add_argument('--check', action='store_true')
    a = ap.parse_args()
    with open(a.zone, 'rb') as f:
        _, data = fastfile.read_zone(f.read(), Path(a.zone).stem)
    v = View(load.ZoneLoad(data, load.image(a.exe)).run())
    bad = n = 0
    for name, h in models(v):
        if a.name and name != a.name:
            continue
        m = Model(v, h)
        n += 1
        if a.check:
            p = check(m)
            bad += bool(p)
            if p:
                print(name, p[:3])
        else:
            print(json.dumps(m.read()))
    if a.check:
        print(f'{n} models, {bad} with problems')


if __name__ == '__main__':
    main()
