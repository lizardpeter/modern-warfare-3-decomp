#!/usr/bin/env python3
"""A small glTF 2.0 binary (.glb) writer for the exporters (export.py): meshes with positions, normals, uvs,
colours, skin joints and weights, a node tree, a skin, materials with a base colour image, and animations.

Call of Duty units are inches with Z up; glTF is metres with Y up: the scene's one root node turns Z up into Y up
and scales by 0.0254, so every value inside stays the game's own.
"""
import json
import math
import struct

ROOT_ROTATION = [-math.sqrt(0.5), 0.0, 0.0, math.sqrt(0.5)]     # -90 degrees about X: Z up -> Y up
INCH = 0.0254


class Glb:
    def __init__(self):
        self.g = {'asset': {'version': '2.0', 'generator': 'modern-warfare-3-decomp tools/assets/export.py'},
                  'scene': 0, 'scenes': [{'nodes': [0]}],
                  'nodes': [{'name': 'root', 'rotation': ROOT_ROTATION, 'scale': [INCH] * 3, 'children': []}],
                  'meshes': [], 'accessors': [], 'bufferViews': [], 'buffers': [], 'materials': [], 'images': [],
                  'textures': [], 'samplers': [{'magFilter': 9729, 'minFilter': 9987}]}
        self.bin = bytearray()
        self.materials = {}

    def _view(self, data, target=None):
        while len(self.bin) % 4:
            self.bin.append(0)
        v = {'buffer': 0, 'byteOffset': len(self.bin), 'byteLength': len(data)}
        if target:
            v['target'] = target
        self.bin += data
        self.g['bufferViews'].append(v)
        return len(self.g['bufferViews']) - 1

    def accessor(self, values, kind, comp='f', target=None, normalized=False):
        """values: a list of tuples (or numbers for SCALAR); kind: SCALAR, VEC2, VEC3, VEC4, MAT4."""
        n = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}[kind]
        flat = [x for v in values for x in (v if n > 1 else (v,))]
        code = {'f': 5126, 'H': 5123, 'B': 5121, 'I': 5125}[comp]
        data = struct.pack(f'<{len(flat)}{comp}', *flat)
        a = {'bufferView': self._view(data, target), 'componentType': code, 'count': len(values), 'type': kind}
        if normalized:
            a['normalized'] = True
        if comp == 'f' and kind in ('VEC3', 'SCALAR') and values:
            cols = [[v[i] if n > 1 else v for v in values] for i in range(n)]
            a['min'] = [min(c) for c in cols]
            a['max'] = [max(c) for c in cols]
        self.g['accessors'].append(a)
        return len(self.g['accessors']) - 1

    def material(self, name, image_uri=None, alpha=None):
        if name in self.materials:
            return self.materials[name]
        m = {'name': name or 'none', 'pbrMetallicRoughness': {'metallicFactor': 0.0, 'roughnessFactor': 0.8},
             'doubleSided': False}
        if image_uri:
            self.g['images'].append({'uri': image_uri})
            self.g['textures'].append({'source': len(self.g['images']) - 1, 'sampler': 0})
            m['pbrMetallicRoughness']['baseColorTexture'] = {'index': len(self.g['textures']) - 1}
        if alpha:
            m['alphaMode'] = alpha
        self.g['materials'].append(m)
        self.materials[name] = len(self.g['materials']) - 1
        return self.materials[name]

    def node(self, node, parent=0):
        self.g['nodes'].append(node)
        i = len(self.g['nodes']) - 1
        self.g['nodes'][parent].setdefault('children', []).append(i)
        return i

    def mesh(self, name, primitives):
        self.g['meshes'].append({'name': name, 'primitives': primitives})
        return len(self.g['meshes']) - 1

    def write(self, path):
        g = dict(self.g)
        for k in ('meshes', 'accessors', 'bufferViews', 'materials', 'images', 'textures'):
            if not g[k]:
                del g[k]
        while len(self.bin) % 4:
            self.bin.append(0)
        g['buffers'] = [{'byteLength': len(self.bin)}]
        js = json.dumps(g, separators=(',', ':')).encode()
        js += b' ' * (-len(js) % 4)
        with open(path, 'wb') as f:
            f.write(struct.pack('<III', 0x46546C67, 2, 12 + 8 + len(js) + 8 + len(self.bin)))
            f.write(struct.pack('<I4s', len(js), b'JSON') + js)
            f.write(struct.pack('<I4s', len(self.bin), b'BIN\0') + bytes(self.bin))


def normalize(q):
    n = math.sqrt(sum(c * c for c in q)) or 1.0
    return [c / n for c in q]


def quat_matrix(q, t):
    """A column-major 4x4 matrix for rotation q (x, y, z, w, normalised here) then translation t."""
    x, y, z, w = normalize(q)
    return [1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 0,
            2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 0,
            2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y), 0,
            t[0], t[1], t[2], 1]


def inverse_rigid(m):
    """The inverse of a rotation-and-translation column-major matrix."""
    r = [[m[0], m[4], m[8]], [m[1], m[5], m[9]], [m[2], m[6], m[10]]]   # rows of R
    t = m[12:15]
    rt = [[r[j][i] for j in range(3)] for i in range(3)]                 # R^T rows
    nt = [-sum(rt[i][k] * t[k] for k in range(3)) for i in range(3)]
    return [rt[0][0], rt[1][0], rt[2][0], 0, rt[0][1], rt[1][1], rt[2][1], 0,
            rt[0][2], rt[1][2], rt[2][2], 0, nt[0], nt[1], nt[2], 1]


def _mul(a, b):
    """Column-major 4x4 product a * b."""
    return [sum(a[k * 4 + r] * b[c * 4 + k] for k in range(4)) for c in range(4) for r in range(4)]


def check(path):
    """Problems with a .glb this module wrote (empty when none): the container, every accessor inside its buffer
    view, indices inside their primitive's vertices, triangle winding agreeing with the vertex normals (counter-
    clockwise in glTF), joints inside the skin, and each joint's rest world matrix times its inverse bind matrix
    the identity (a skin binding in the pose it was modelled in). Returns (problems, info): info['winding'] is
    (triangles facing their vertex normals, triangles) over primitives whose normals vary (some models carry one
    constant normal, weapon_mp7_iw5's [0, -1, 0]: the data's, not a winding question); info['rest_differs'] lists
    the joints whose rest pose differs from their bind pose."""
    b = open(path, 'rb').read()
    problems, notes = [], []
    info = {'winding': (0, 0), 'rest_differs': notes}
    magic, _, length = struct.unpack_from('<III', b)
    if magic != 0x46546C67 or length != len(b):
        return ['not a glb'], info
    jl = struct.unpack_from('<I', b, 12)[0]
    g = json.loads(b[20:20 + jl])
    data = b[28 + jl:]
    width = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4, 'MAT4': 16}
    fmt = {5126: 'f', 5125: 'I', 5123: 'H', 5121: 'B'}

    def acc(i):
        a = g['accessors'][i]
        v = g['bufferViews'][a['bufferView']]
        n = a['count'] * width[a['type']]
        if v['byteOffset'] + v['byteLength'] > len(data) or n * struct.calcsize(fmt[a['componentType']]) != v['byteLength']:
            problems.append(f'accessor {i} outside its view')
            return []
        flat = struct.unpack_from(f'<{n}{fmt[a["componentType"]]}', data, v['byteOffset'])
        w = width[a['type']]
        return [flat[k:k + w] for k in range(0, n, w)] if w > 1 else list(flat)

    for i in range(len(g.get('accessors', []))):
        acc(i)
    joints = g['skins'][0]['joints'] if g.get('skins') else []
    agree = total = 0
    for m in g.get('meshes', []):
        for p in m['primitives']:
            pos, nrm = acc(p['attributes']['POSITION']), acc(p['attributes']['NORMAL'])
            idx = acc(p['indices'])
            if len(idx) % 3 or (idx and max(idx) >= len(pos)):
                problems.append(f'{m["name"]}: indices outside the vertices')
                continue
            if len({tuple(n) for n in nrm}) == 1:
                continue
            for k in range(0, len(idx), 3):
                a, c, d = (pos[idx[k + j]] for j in range(3))
                e1 = [c[j] - a[j] for j in range(3)]
                e2 = [d[j] - a[j] for j in range(3)]
                fn = [e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]]
                vn = [sum(nrm[idx[k + j]][q] for j in range(3)) for q in range(3)]
                if any(fn):
                    total += 1
                    agree += sum(fn[q] * vn[q] for q in range(3)) > 0
        for p in m['primitives']:
            if 'JOINTS_0' in p['attributes'] and max(max(j) for j in acc(p['attributes']['JOINTS_0'])) >= len(joints):
                problems.append(f'{m["name"]}: joints outside the skin')
    info['winding'] = (agree, total)
    if joints:
        nodes = g['nodes']
        parent = {c: i for i, n in enumerate(nodes) for c in n.get('children', [])}
        world = {}

        def at(i):
            if i not in world:
                n = nodes[i]
                local = quat_matrix(n.get('rotation', [0, 0, 0, 1]), n.get('translation', [0, 0, 0]))
                world[i] = _mul(at(parent[i]), local) if parent.get(i, 0) != 0 else local
            return world[i]
        for j, ibm in zip(joints, acc(g['skins'][0]['inverseBindMatrices'])):
            m = _mul(at(j), list(ibm))
            if max(abs(m[k] - (1.0 if k % 5 == 0 else 0.0)) for k in range(16)) > 1e-3:
                notes.append(nodes[j]['name'])
    return problems, info
