#!/usr/bin/env python3
"""The Rust readers (tools/assets/rust/iw5zone: `iw5zone read <kind> ...`) against the Python ones: for each kind,
every asset of the given zones, read with the zones together (stubs resolved across them), must give the same JSON
(compared as parsed values; floats equal).

    python3 tests/assets/readers_check.py <iw5mp_ship exe> <zone dir> <iw5zone binary> [--install DIR|URL]
        [--zones kind=zone,zone ...] [kind ...]
"""
import json
import math
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools' / 'assets'), str(ROOT / 'tools' / 'assets' / 'loaders'), str(ROOT / 'tests' / 'assets')]
import load  # noqa: E402
import test_zones  # noqa: E402
import view  # noqa: E402

ZONES = {'models': ['common_mp', 'mp_seatown'], 'materials': ['code_post_gfx_mp', 'common_mp', 'ui_mp', 'mp_seatown'],
         'anims': ['common_mp', 'mp_seatown'], 'maps': ['mp_seatown'],
         # (code_post_gfx_mp, ui_mp, common_mp and mp_seatown, 4,393 images, agree too: --zones images=... locally)
         'images': ['code_post_gfx_mp', 'ui_mp'],
         'misc': ['code_post_gfx_mp', 'common_mp', 'patch_mp', 'mp_seatown'],
         'cards': ['code_post_gfx_mp', 'ui_mp', 'common_mp', 'patch_mp']}
# single player's (test_zones.SP_PINS); it has no calling cards
ZONES_SP = {'models': ['common', 'berlin'], 'materials': ['code_post_gfx', 'common', 'ui', 'berlin'],
            'anims': ['so_ied_berlin', 'berlin'], 'maps': ['berlin'], 'images': ['code_post_gfx', 'ui'],
            'misc': ['code_post_gfx', 'common', 'patch', 'berlin']}
INSTALL = None      # --install <folder or URL>: the archives, for the images


MAP_CHUNK = 65536   # main.rs MAP_CHUNK


def map_records(m):
    """mapdata.Map.read split into the records the Rust reader prints: the world's and the collision's big arrays
    each on their own, in records of MAP_CHUNK elements named <record>.<first index> (a level's vertices do not fit
    in memory as one JSON value on each side)."""
    w, c = dict(m['world']), dict(m['collision'])
    big_w = {k: w.pop(k) for k in ('vertices', 'surfaces', 'staticModels')}
    big_c = {k: c.pop(k) for k in ('vertices', 'triangles', 'brushes')}

    def chunks(name, items):
        return [(f'{name}.{i}', items[i:i + MAP_CHUNK]) for i in range(0, len(items), MAP_CHUNK)]
    return ([('world', w)] + [r for k, x in big_w.items() for r in chunks(f'world.{k}', x)]
            + [('lights', m['lights']), ('entities', m['entities']), ('collision', c)]
            + [r for k, x in big_c.items() for r in chunks(f'collision.{k}', x)])


def python(kind, views):
    if kind == 'models':
        import xmodel
        surfaces = xmodel.Surfaces(views)
        for zi, v in enumerate(views):
            for n, h in xmodel.models(v):
                if (n or '').startswith(','):
                    continue
                yield zi, n, xmodel.Model(v, h, surfaces).read()
    if kind == 'cards':
        import cards
        yield len(views) - 1, 'cards', cards.Cards(views).read()
    if kind == 'misc':
        import zlib
        import rawdata
        import sound
        import stringtable
        for zi, v in enumerate(views):
            yield zi, 'aliases', sound.aliases(v)
            ls = []
            for n, h in sound.loaded_sounds(v):
                if n.startswith(','):
                    continue
                s = sound.loaded(v, h)
                ls.append({'name': s['name'], **{k: s[k] for k in ('wFormatTag', 'nChannels', 'nSamplesPerSec',
                           'nAvgBytesPerSec', 'nBlockAlign', 'wBitsPerSample', 'dataLen')}, 'crc': zlib.crc32(s['data'])})
            yield zi, 'loaded_sounds', ls
            yield zi, 'stringtables', [stringtable.read(v, h) for n, h in stringtable.tables(v)]
            raws = []
            for k, n, h, st in v.assets('rawfile'):
                try:
                    name, d = rawdata.rawfile(v, h)
                    raws.append({'name': name, 'size': len(d), 'crc': zlib.crc32(d)})
                except Exception:
                    raws.append({'error': True})
            yield zi, 'rawfiles', raws
            scripts = []
            for k, n, h, st in v.assets('scriptfile'):
                try:
                    name, b, c = rawdata.scriptfile(v, h)
                    scripts.append({'name': name, 'size': len(b), 'crc': zlib.crc32(b), 'bytecode': [len(c), zlib.crc32(c)]})
                except Exception:
                    scripts.append({'error': True})
            yield zi, 'scriptfiles', scripts
            yield zi, 'localize', rawdata.localize(v)
    if kind == 'images':
        import zlib
        import image
        import iwd
        backing = load.image(EXE)
        fs = iwd.Iwd(INSTALL, build=backing.build) if INSTALL else None
        images = image.Images(fs, views, image.wavelet_tables(backing))
        for zi, v in enumerate(views):
            seen = set()
            for t, h in v.z.linked:
                if t != 10 or h in seen:
                    continue
                seen.add(h)
                n = v.asset_name('image', h)
                try:
                    img = images.read(v, h)
                except Exception:
                    yield zi, n, {'error': True}
                    continue
                d = {k: img[k] for k in ('name', 'source', 'd3d', 'format', 'map', 'width', 'height', 'depth',
                                         'faces', 'levels')}
                d['mips'] = [{**{k: m[k] for k in ('level', 'face', 'width', 'height', 'depth') if k in m},
                              'size': len(m['data']), 'crc': zlib.crc32(m['data'])} for m in img['mips']]
                yield zi, n, d
    if kind == 'maps':
        import mapdata
        for zi, v in enumerate(views):
            for name, value in map_records(mapdata.Map(v).read()):
                yield zi, name, value
    if kind == 'anims':
        import xanim
        times = (0.0, 0.137, 0.5, 0.731, 0.999)
        for zi, v in enumerate(views):
            for n, h in xanim.anims(v):
                if (n or '').startswith(','):
                    continue
                d = xanim.Anim(v, h).read()
                d['samples'] = [[list(x) for x in xanim.sample(d, t)] for t in times]
                d['delta_samples'] = [list(xanim.sample_delta(d, t)) for t in times + (1.0,)]
                yield zi, n, d
    if kind == 'materials':
        import material
        techsets = material.Techsets(views)
        for zi, v in enumerate(views):
            for n, h in material.materials(v):
                yield zi, n, material.read(v, h, techsets)


def same(a, b, path='', out=None):
    """The first difference between two parsed JSON values, or None."""
    if isinstance(a, float) or isinstance(b, float):
        if isinstance(a, (int, float)) and isinstance(b, (int, float)) and (a == b or (math.isnan(a) and math.isnan(b))):
            return None
        return f'{path}: {a!r} vs {b!r}'
    if isinstance(a, dict) and isinstance(b, dict):
        if list(a) != list(b):
            return f'{path}: keys {list(a)} vs {list(b)}'
        for k in a:
            d = same(a[k], b[k], f'{path}.{k}')
            if d:
                return d
        return None
    if isinstance(a, (list, tuple)) and isinstance(b, (list, tuple)):
        if len(a) != len(b):
            return f'{path}: {len(a)} items vs {len(b)}'
        for i, (x, y) in enumerate(zip(a, b)):
            d = same(x, y, f'{path}[{i}]')
            if d:
                return d
        return None
    return None if a == b else f'{path}: {a!r} vs {b!r}'


def check_iwis(exe, rust):
    """The 23 wavelet IWIs (test_images.WAVELET_IWIS) through `iw5zone iwi`, against image.py."""
    import zlib
    import image
    import iwd
    import test_images
    backing = load.image(exe)
    fs = iwd.Iwd(INSTALL, build=backing.build)
    images = image.Images(fs, (), image.wavelet_tables(backing))
    out = subprocess.run([rust, 'iwi', exe, INSTALL, *test_images.WAVELET_IWIS], capture_output=True, text=True)
    if out.returncode:
        return f'the Rust reader failed: {out.stderr.strip()[-300:]}'
    rs = [json.loads(line) for line in out.stdout.splitlines()]
    for path, r in zip(test_images.WAVELET_IWIS, rs):
        img = images.read_file(path[len('images/'):-len('.iwi')])
        d = {k: img[k] for k in ('name', 'source', 'd3d', 'format', 'map', 'width', 'height', 'depth', 'faces',
                                 'levels')}
        d['mips'] = [{**{k: m[k] for k in ('level', 'face', 'width', 'height')}, 'size': len(m['data']),
                      'crc': zlib.crc32(m['data'])} for m in img['mips']]
        diff = same(json.loads(json.dumps(d)), r)
        if diff:
            return f'{path}: {diff}'
    return None if len(rs) == len(test_images.WAVELET_IWIS) else f'{len(rs)} images from Rust'


def main():
    global INSTALL, EXE
    args = sys.argv[1:]
    if '--install' in args:
        i = args.index('--install')
        INSTALL = args[i + 1]
        del args[i:i + 2]
    overrides = {}
    while '--zones' in args:
        i = args.index('--zones')
        k, zs = args[i + 1].split('=')
        overrides[k] = zs.split(',')
        del args[i:i + 2]
    exe, dest, rust = args[0], Path(args[1]), args[2]
    EXE = exe
    backing = load.image(exe)
    zones = {**(ZONES_SP if backing.build == 'iw5sp_ship' else ZONES), **overrides}
    kinds = args[3:] or list(zones) + (['iwis'] if INSTALL else [])
    failed = 0
    for kind in kinds:
        if kind == 'iwis':
            diff = check_iwis(exe, rust)
            print(f"{'ok  ' if not diff else 'FAIL'} iwis: the 23 wavelet IWIs" + (f': {diff}' if diff else ''))
            failed += bool(diff)
            continue
        names = zones[kind]
        paths = [test_zones.fetch(n, dest) for n in names]
        views = []
        for n, p in zip(names, paths):
            data = test_zones.read(n, dest, backing.build)
            views.append(view.View(load.ZoneLoad(data, backing).run()))
        # streamed, one asset at a time: a model's JSON is large
        extra = ['--install', INSTALL] if INSTALL and kind == 'images' else []
        proc = subprocess.Popen([rust, 'read', kind, exe, *map(str, paths), *extra], stdout=subprocess.PIPE,
                                stderr=subprocess.PIPE, text=True, bufsize=1 << 20)
        diff, count = None, 0
        for zi, n, d in python(kind, views):
            a = json.loads(json.dumps({'zone': zi, 'name': n, 'data': d}))
            line = proc.stdout.readline()
            if not line:
                diff = f'Rust stopped after {count} assets'
                break
            count += 1
            d = same(a, json.loads(line))
            if d:
                diff = f'{n}: {d}'
                break
        if not diff and proc.stdout.readline():
            diff = 'Rust gives more assets than Python'
        proc.stdout.close()
        proc.kill()
        err = proc.stderr.read()
        proc.wait()
        if diff and err.strip():
            diff += f' ({err.strip()[-300:]})'
        py = range(count)
        print(f"{'ok  ' if not diff else 'FAIL'} {kind} ({', '.join(names)}): {len(py)} assets" + (f': {diff}' if diff else ''))
        failed += bool(diff)
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
