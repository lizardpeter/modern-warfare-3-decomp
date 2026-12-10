#!/usr/bin/env python3
"""Animations (XAnimParts) as key frames per bone: the reference reader the Forge importer ports
(docs/assets/animations.md has every rule and the code it comes from).

    python3 tools/assets/xanim.py <iw5mp_ship exe> <zone.ff> [--name N]

`Anim(view, header).read()` gives {name, numframes, framerate, frequency, looping, parts: [{name, rot, trans}],
notetracks: [{name, time}], delta: {trans, rot}}:

- a part's `rot` is {'kind': 'none' | 'simple' | 'full', 'keys': [(frame, [x, y, z, w]), ...]}: none keeps the
  identity (0, 0, 0, 1); simple rotates about Z only (x = y = 0); one key means the same rotation for every frame.
  The values are the stored shorts times 1/32767 (3.051851e-05); the game interpolates them linearly between keys
  and normalises the sum (`sample` reproduces that).
- `trans` is None (the bone keeps its model translation) or {'keys': [(frame, [x, y, z]), ...]}.
- `delta` is the root motion: a translation and a rotation about Z (`quat2`, two shorts) or a full one (`quat`).

The layout of the streams, as XAnimCalcParts reads them (1403495F0 when numframes < 256, 14034A7F0 otherwise):
each part's rotation comes from its place in the bone list, grouped by kind in boneCount order: boneCount[0] parts
with no rotation, [1] simple and animated, [2] full and animated, [3] simple and constant, [4] full and constant.
The translations follow, each naming its part with a byte of dataByte: [5] animated with byte values, [6] animated
with 16-bit values, [7] constant (three floats in dataInt), [8] none. An animated part gives its key count less one
in dataShort; its key frames are bytes in dataByte (numframes < 256) or, past that, u16s in dataShort (fewer than 64
keys) or in `indices` (64 and more, dataShort then holding a coarse table, one frame per 256 keys, that only speeds
the search); its values follow in randomDataShort (rotations: 2 or 4 shorts per key; 16-bit translations: 3 u16s
per key) or randomDataByte (byte translations: 3 per key), translations scaled by the part's six floats in dataInt
(mins, then size: value = mins + key * size).
"""
import math
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / 'loaders'))

QUAT_SCALE = struct.unpack('<f', struct.pack('<f', 3.051851e-05))[0]   # 1403495F0: (float)(int)s * 3.051851e-05


def f32(x):
    """x rounded to a float, as the game's single-precision arithmetic rounds each step: translations are
    mins + key * size computed in floats, and a large mins loses the low bits the way the game loses them."""
    return struct.unpack('<f', struct.pack('<f', x))[0]


class Stream:
    def __init__(self, data, fmt):
        self.data, self.fmt, self.size, self.p = data, fmt, struct.calcsize(fmt), 0

    def take(self, n=1):
        out = struct.unpack_from(f'<{n}{self.fmt[-1]}', self.data, self.p * self.size) if n else ()
        self.p += n
        return out

    def one(self):
        return self.take(1)[0]


class Anim:
    def __init__(self, view, header):
        self.v, self.h = view, header
        self.a = view.asset('xanim', header, 0)

    def _array(self, field, n, size):
        p = self.v.u64(self.h + next(f.offset for f in self.v.L.struct('XAnimParts').fields if f.name == field))
        return self.v.rd(p, n * size) if p and n else b''

    def read(self):
        a = self.a
        counts = a['boneCount']
        nparts = sum(counts[:5])
        names = struct.unpack(f'<{counts[9]}H', self._array('names', counts[9], 2)) if counts[9] else ()
        z = self.v.z

        def sname(sid):
            s = z.script_strings[sid - 1] if 0 < sid <= len(z.script_strings) else None
            return s.decode('latin-1') if isinstance(s, bytes) else s
        nf = a['numframes']
        big = nf >= 0x100
        dbyte = Stream(self._array('dataByte', a['dataByteCount'], 1), 'B')
        dshort = Stream(self._array('dataShort', a['dataShortCount'], 2), 'h')
        dint = Stream(self._array('dataInt', a['dataIntCount'], 4), 'f')
        rshort = Stream(self._array('randomDataShort', a['randomDataShortCount'], 2), 'h')
        rbyte = Stream(self._array('randomDataByte', a['randomDataByteCount'], 1), 'B')
        index_count = a['indexCount'] if big else 0
        indices = Stream(self._array('indices', index_count, 2), 'H')

        def frames():
            """One animated part's key frames, as XAnimCalcParts finds them."""
            n = dshort.one() & 0xFFFF
            if not big:
                return list(dbyte.take(n + 1))
            if n < 0x40:
                return [x & 0xFFFF for x in dshort.take(n + 1)]
            dshort.take(((n - 1) >> 8) + 2)     # the coarse table, one frame per 256 keys
            return list(indices.take(n + 1))

        parts = [{'name': sname(names[i]) if i < len(names) else None, 'rot': None, 'trans': None}
                 for i in range(max(nparts, len(names)))]
        i = 0
        for _ in range(counts[0]):
            parts[i]['rot'] = {'kind': 'none', 'keys': [(0, [0.0, 0.0, 0.0, 1.0])]}
            i += 1
        for kind, width in (('simple', 2), ('full', 4)):
            n = counts[1] if kind == 'simple' else counts[2]
            for _ in range(n):
                fr = frames()
                vals = rshort.take(width * len(fr))
                keys = []
                for k, f in enumerate(fr):
                    q = [f32(c * QUAT_SCALE) for c in vals[width * k:width * k + width]]
                    keys.append((f, [0.0, 0.0] + q if width == 2 else q))
                parts[i]['rot'] = {'kind': kind, 'keys': keys}
                i += 1
        for kind, width in (('simple', 2), ('full', 4)):
            n = counts[3] if kind == 'simple' else counts[4]
            for _ in range(n):
                q = [f32(c * QUAT_SCALE) for c in dshort.take(width)]
                parts[i]['rot'] = {'kind': kind, 'keys': [(0, [0.0, 0.0] + q if width == 2 else q)]}
                i += 1
        for small in (True, False):
            for _ in range(counts[5] if small else counts[6]):
                part = dbyte.one()
                fr = frames()
                mins, size = dint.take(3), dint.take(3)
                raw = rbyte.take(3 * len(fr)) if small else [x & 0xFFFF for x in rshort.take(3 * len(fr))]
                keys = [(f, [f32(f32(raw[3 * k + c] * size[c]) + mins[c]) for c in range(3)])
                        for k, f in enumerate(fr)]
                parts[part]['trans'] = {'keys': keys, 'mins': list(mins), 'size': list(size),
                                        'raw': [list(raw[3 * k:3 * k + 3]) for k in range(len(fr))]}
        for _ in range(counts[7]):
            part = dbyte.one()
            parts[part]['trans'] = {'keys': [(0, list(dint.take(3)))]}
        for _ in range(counts[8]):
            dbyte.one()
        used = {'dataByte': (dbyte.p, a['dataByteCount']), 'dataShort': (dshort.p, a['dataShortCount']),
                'dataInt': (dint.p, a['dataIntCount']), 'randomDataShort': (rshort.p, a['randomDataShortCount']),
                'randomDataByte': (rbyte.p, a['randomDataByteCount']), 'indices': (indices.p, index_count)}
        notify = self._array('notify', a['notifyCount'], 8)
        notes = []
        for k in range(a['notifyCount']):
            sid, t = struct.unpack_from('<Hxxf', notify, 8 * k)
            notes.append({'name': sname(sid), 'time': t})
        return {'name': a['name'], 'numframes': nf, 'framerate': a['framerate'], 'frequency': a['frequency'],
                'looping': bool(a['flags'] & 1), 'flags': a['flags'], 'assetType': a['assetType'],
                'boneCount': counts, 'parts': parts, 'notetracks': notes, 'delta': self.delta(), 'used': used}

    def delta(self):
        """The root motion (XAnimDeltaPart): trans as XAnimPartTrans (14034EB00 at the end, 14034C1B0 during: frame0
        when size is 0, else mins + key * size with byte or u16 keys and the key frames in place after the frames
        struct), and the rotation, quat2 (z, w) or quat (x, y, z, w), shorts times 1/32767 when normalised."""
        d = self.a['deltaPart']
        if not isinstance(d, dict):
            return None
        out = {}
        t = d.get('trans')
        if isinstance(t, dict):
            if t['size'] == 0:
                out['trans'] = {'keys': [(0, t['frame0'])]}
            else:
                n = t['size'] + 1
                raw = t['frames']
                keys = []
                for k in range(n):
                    v = raw[3 * k:3 * k + 3]
                    keys.append((t['indices'][k], [f32(f32(v[c] * t['size3'][c]) + t['mins'][c]) for c in range(3)]))
                out['trans'] = {'keys': keys, 'mins': t['mins'], 'size': t['size3'],
                                'raw': [raw[3 * k:3 * k + 3] for k in range(n)]}
        for name, width in (('quat2', 2), ('quat', 4)):
            q = d.get(name)
            if isinstance(q, dict):
                if q['size'] == 0:
                    vals, idx = [q['frame0']], [0]
                else:
                    f = q['frames']
                    vals = [f[width * k:width * k + width] for k in range(q['size'] + 1)]
                    idx = q['indices']
                keys = [(fr, [0.0, 0.0] + [c * QUAT_SCALE for c in v] if width == 2 else [c * QUAT_SCALE for c in v])
                        for fr, v in zip(idx, vals)]
                out['rot'] = {'kind': 'simple' if width == 2 else 'full', 'keys': keys,
                              'raw': [list(v) for v in vals]}
        return out


def key_at(keys, frame):
    """The key pair around `frame` as XAnimCalcParts searches it: k with keys[k] <= frame < keys[k + 1]."""
    for k in range(len(keys) - 1):
        if keys[k][0] <= frame < keys[k + 1][0]:
            return k
    return len(keys) - 2


def sample(anim, t):
    """The rotation and translation of every part at time t (0 <= t < 1) as XAnimCalcParts accumulates them with
    weight 1: rotations lerped between the keys around frame numframes * t (unnormalised), translations likewise, or
    None where the part has none. [(quat, trans or None)]."""
    nf = anim['numframes']
    ft = f32(nf * f32(t))
    frame = int(ft)
    out = []
    for p in anim['parts']:
        def lerp(keys):
            if len(keys) == 1:
                return keys[0][1]
            k = key_at(keys, frame)
            (f0, a), (f1, b) = keys[k], keys[k + 1]
            x = f32(f32(ft - f0) / (f1 - f0))
            return [u * (1 - x) + v * x for u, v in zip(a, b)]
        q = lerp(p['rot']['keys']) if p['rot'] else [0.0, 0.0, 0.0, 1.0]
        tr = None
        if p['trans']:
            keys = p['trans']['keys']
            if 'raw' in p['trans'] and len(keys) > 1:
                k = key_at(keys, frame)
                f0, f1 = keys[k][0], keys[k + 1][0]
                x = f32(f32(ft - f0) / (f1 - f0))
                r0, r1 = p['trans']['raw'][k], p['trans']['raw'][k + 1]
                x = f32(x)
                tr = [f32(f32(f32(f32(f32(r1[c] - r0[c]) * x) + r0[c]) * p['trans']['size'][c])
                          + p['trans']['mins'][c]) for c in range(3)]
            else:
                tr = keys[0][1]
        out.append((q, tr))
    return out


def sample_delta(anim, t):
    """The root motion at time t as XAnim_CalcDeltaForTime (14034EA00, quat2) and XAnim_CalcDelta3DForTime
    (14034E8E0, quat) give it: the rotation's shorts lerped between the keys around frame numframes * t (the last key
    at t = 1 or for a one-frame animation; (0, 32767) or (0, 0, 0, 32767) when there is none), and the translation
    (14034C1B0 during, 14034EB00 at the end; zero when there is none). (rotation, translation)."""
    d = anim['delta'] or {}
    nf = anim['numframes']
    ft = f32(nf * f32(t))
    frame = int(ft)
    end = t == 1.0 or nf == 0

    def lerp(keys, raw, scale=None):
        if len(raw) == 1:
            return list(raw[0])
        if end:
            return list(raw[-1])
        k = key_at(keys, frame)
        f0, f1 = keys[k][0], keys[k + 1][0]
        x = f32(f32(ft - f0) / (f1 - f0))
        return [(b - a) * x + a for a, b in zip(raw[k], raw[k + 1])]
    r = d.get('rot')
    if r:
        rot = lerp(r['keys'], r['raw'])
    else:
        rot = None
    tr = d.get('trans')
    if tr is None:
        trans = [0.0, 0.0, 0.0]
    elif 'raw' not in tr:
        trans = list(tr['keys'][0][1])
    else:
        v = lerp(tr['keys'], tr['raw'])
        trans = [f32(f32(f32(v[c]) * tr['size'][c]) + tr['mins'][c]) for c in range(3)]
    return rot, trans


def normalize(q):
    n = math.sqrt(sum(c * c for c in q)) or 1.0
    return [c / n for c in q]


def anims(view):
    """(name, header) of every animation the zone links, once each."""
    seen = set()
    for t, h in view.z.linked:
        if t == 2 and h not in seen:
            seen.add(h)
            yield view.asset_name('xanim', h), h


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
    for name, h in anims(v):
        if a.name and name != a.name:
            continue
        print(json.dumps(Anim(v, h).read()))


if __name__ == '__main__':
    main()
