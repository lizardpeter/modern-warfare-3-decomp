#!/usr/bin/env python3
"""String tables (StringTable: name, columnCount, rowCount, then rowCount x columnCount cells of {string, hash}) as
rows of strings, and as CSV.

    python3 tools/assets/stringtable.py <iw5mp_ship exe> <zone.ff> [--name mp/cardtitletable.csv] [--out DIR]

A table loaded later replaces one of the same name (patch_mp's mp/cardtitletable.csv replaces code_post_gfx_mp's:
DB_LinkXAssetEntry keeps the newer of two assets with a name, the zones loading in the order of docs/install.md).
"""
import csv
import io
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / 'loaders'))
from xmodel import Reader  # noqa: E402

CELL = 0x10     # StringTableCell: const char *string, int hash


def read(view, header):
    r = Reader(view)
    T = 'StringTable'
    cols, rows = r.u(T, 'columnCount', header), r.u(T, 'rowCount', header)
    p = r.u(T, 'values', header)
    raw = view.rd(p, CELL * cols * rows) if p and cols and rows else b''
    cells = []
    for k in range(cols * rows):
        s, h = struct.unpack_from('<Qi', raw, CELL * k)
        cells.append(view.cstr(s) if s else '')
    return {'name': view.cstr(r.u(T, 'name', header)), 'columns': cols,
            'rows': [cells[i * cols:(i + 1) * cols] for i in range(rows)]}


def to_csv(table):
    f = io.StringIO()
    csv.writer(f, lineterminator='\n').writerows(table['rows'])
    return f.getvalue()


def tables(view):
    """(name, header) of the zone's string tables."""
    for k, n, h, st in view.assets('stringtable'):
        yield n, h


def main():
    import argparse
    import fastfile
    import load
    from view import View
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('exe')
    ap.add_argument('zone')
    ap.add_argument('--name')
    ap.add_argument('--out')
    a = ap.parse_args()
    with open(a.zone, 'rb') as f:
        _, data = fastfile.read_zone(f.read(), Path(a.zone).stem)
    v = View(load.ZoneLoad(data, load.image(a.exe)).run())
    for name, h in tables(v):
        if a.name and name != a.name:
            continue
        t = read(v, h)
        if a.out:
            path = Path(a.out) / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(to_csv(t))
        else:
            print(f'{name}: {len(t["rows"])} rows x {t["columns"]}')


if __name__ == '__main__':
    main()
