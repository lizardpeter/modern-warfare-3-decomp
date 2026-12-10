#!/usr/bin/env python3
"""Calling cards (titles), emblems (icons) and name plates: the game's tables joined with their materials, images
and names (docs/assets/cards.md).

    python3 tools/assets/cards.py <iw5mp_ship exe> <zone dir> <install folder or URL> [--png DIR] [--json FILE]

The tables are string tables in the startup zones, the later zone's winning (patch_mp's mp/cardtitletable.csv
replaces code_post_gfx_mp's):

- mp/cardtitletable.csv (calling cards): id, the localized name's key, the material, then the unlock columns
  (as the table gives them: three flags, an unused one, how it is unlocked, the localized description's key, ...);
- mp/cardicontable.csv (emblems): id, material, an unused column, the localized description's key;
- mp/cardnameplatetable.csv: id, material.

A card's picture is its material's color map (common_mp holds the iw5_cardtitle_* and cardicon_* materials), the
image read from images/<name>.iwi (image.py). Names come from the localize entries of the zones given
(patch_mp, localized_common_mp...).
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / 'loaders'))
import material as material_mod  # noqa: E402
import rawdata  # noqa: E402
import stringtable  # noqa: E402

TABLES = {'titles': 'mp/cardtitletable.csv', 'emblems': 'mp/cardicontable.csv',
          'nameplates': 'mp/cardnameplatetable.csv'}
COLUMNS = {
    'titles': ['id', 'name', 'material', 'unlock1', 'unlock2', 'unlock3', 'unused', 'unlockedBy', 'description',
               'extra'],
    'emblems': ['id', 'material', 'unused', 'description'],
    'nameplates': ['id', 'material'],
}


class Cards:
    def __init__(self, views):
        """views: the loaded zones, in load order (later zones win)."""
        self.views = list(views)
        self.tables, self.text, self.materials = {}, {}, {}
        for v in self.views:
            for name, h in stringtable.tables(v):
                self.tables[name] = stringtable.read(v, h)
            self.text.update(rawdata.localize(v))
            for name, h in material_mod.materials(v):
                if name and not name.startswith(','):
                    self.materials[name] = (v, h)

    def color_map(self, mat):
        """The image of the material's color map (or its first texture), as (view, image header), or None."""
        found = self.materials.get(mat)
        if not found:
            return None
        v, h = found
        m = material_mod.read(v, h)
        tex = sorted(m.get('textures', []), key=lambda t: t['semantic'] != 'color_map')
        for t in tex:
            for tt, hh in v.z.linked:
                if tt == 10 and v.asset_name('image', hh) == t['image']:
                    return v, hh
        return None

    def read(self):
        out = {}
        for kind, table in TABLES.items():
            t = self.tables.get(table)
            rows = []
            for row in (t['rows'] if t else []):
                e = {c: (row[i] if i < len(row) else '') for i, c in enumerate(COLUMNS[kind])}
                for key in ('name', 'description'):
                    if e.get(key):
                        e[key + 'Text'] = self.text.get(e[key])
                e['image'] = None
                cm = self.color_map(e['material']) if e.get('material') else None
                if cm:
                    e['image'] = cm[0].asset_name('image', cm[1])
                rows.append(e)
            out[kind] = rows
        return out


def main():
    import argparse
    import json
    import fastfile
    import image
    import iwd
    import load
    from view import View
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('exe')
    ap.add_argument('zones')
    ap.add_argument('install')
    ap.add_argument('--png')
    ap.add_argument('--json')
    a = ap.parse_args()
    backing = load.image(a.exe)
    views = []
    for z in ('code_post_gfx_mp', 'localized_code_post_gfx_mp', 'common_mp', 'localized_common_mp', 'patch_mp'):
        path = Path(a.zones) / f'{z}.ff'
        if path.exists():
            _, data = fastfile.read_zone(path.read_bytes(), z)
            views.append(View(load.ZoneLoad(data, backing).run()))
    cards = Cards(views)
    out = cards.read()
    print(', '.join(f'{k} {len(v)} ({sum(1 for x in v if x["image"])} with a picture)' for k, v in out.items()))
    if a.json:
        Path(a.json).write_text(json.dumps(out, indent=1))
    if a.png:
        images = image.Images(iwd.Iwd(a.install, build=backing.build), views, image.wavelet_tables(backing))
        for kind, rows in out.items():
            d = Path(a.png) / kind
            d.mkdir(parents=True, exist_ok=True)
            for e in rows:
                cm = cards.color_map(e['material']) if e.get('material') else None
                if cm:
                    image.to_png(images.read(*cm), d / f"{e['id']}.png")


if __name__ == '__main__':
    main()
