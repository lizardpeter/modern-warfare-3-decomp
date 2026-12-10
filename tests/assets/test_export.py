#!/usr/bin/env python3
"""The exporter (tools/assets/export.py, docs/assets/export.md): every model, animation and the map of the given
zones export to glTF binaries that gltf.check() passes: accessors inside their buffers, indices inside their
vertices, joints inside their skins. Over all of them at least 99% of triangles must face their vertex normals
(the winding: the game's clockwise faces become glTF's counter-clockwise ones; the rest are the data's own two-sided
and hand-flipped faces). Every skinned model's joints must rest where they are bound except in the view hands, whose
tag_view (and all below it) the data gives a rest pose apart from its bind pose (docs/assets/models.md). The map's
JSON files must parse. Textures are not exported here (test_images.py covers them).

    python3 tests/assets/test_export.py <iw5mp_ship exe> <zone dir> [zone ...]
"""
import json
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools' / 'assets'), str(ROOT / 'tools' / 'assets' / 'loaders'), str(ROOT / 'tests' / 'assets')]
import export  # noqa: E402
import gltf  # noqa: E402
import test_zones  # noqa: E402

DEFAULT = ['code_post_gfx_mp', 'common_mp', 'patch_mp', 'mp_seatown_load', 'mp_seatown']
DEFAULT_SP = ['code_post_gfx', 'common', 'patch', 'so_ied_berlin']   # test_zones.SP_PINS
REST_DIFFERS = ('viewhands_', 'viewmodel_base_viewhands')   # in single player too (viewhands_delta, ...)


def main():
    exe, dest = sys.argv[1], Path(sys.argv[2])
    names = sys.argv[3:] or (DEFAULT_SP if test_zones.build_of(exe) == 'iw5sp_ship' else DEFAULT)
    build = test_zones.build_of(exe)
    zones = [test_zones.fetch(n, dest) for n in names]
    if build == 'iw5sp_ship':
        for n in names:
            test_zones.read(n, dest, build)       # unsigned zones: their pins
    failed = 0
    with tempfile.TemporaryDirectory() as out:
        e = export.Exporter(exe, zones, None, out, textures=False)
        for kind in ('models', 'anims', 'maps'):
            getattr(e, kind)()
        agree = total = 0
        files = sorted(Path(out).rglob('*.glb'))
        for f in files:
            problems, info = gltf.check(f)
            a, t = info['winding']
            agree, total = agree + a, total + t
            if info['rest_differs'] and not f.name.startswith(REST_DIFFERS):
                problems.append(f'rest pose differs from bind pose: {info["rest_differs"][:4]}')
            if problems:
                failed += 1
                print(f'FAIL {f.relative_to(out)}: {problems[:3]}')
        for f in Path(out).rglob('maps/*/*.json'):
            json.loads(f.read_text())
        counts = {k: len(list(Path(out).glob(f'{k}/*.glb'))) for k in ('models', 'anims')}
        maps = len(list(Path(out).glob('maps/*/world.glb')))
        print(f'{len(files)} glTF files ({counts["models"]} models, {counts["anims"]} animations, {maps} maps), '
              f'{failed} failed; {agree} of {total} triangles face their normals ({agree / max(total, 1):.4%})')
        if total and agree < 0.99 * total:
            failed += 1
            print('FAIL winding')
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
