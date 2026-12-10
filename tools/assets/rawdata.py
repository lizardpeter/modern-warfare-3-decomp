#!/usr/bin/env python3
"""Raw files, script files and localized strings.

- RawFile (0x18): name, compressedLen, len, buffer. With compressedLen > 0 the buffer is compressedLen bytes of a
  zlib stream inflating to len bytes; else len bytes as they are. `rawfile` checks the inflated size.
- ScriptFile (0x28): name, compressedLen, len, bytecodeLen, buffer (compressedLen bytes inflating to len: the
  compiled script's data), bytecode (bytecodeLen bytes, as they are).
- LocalizeEntry (0x10): value, name: a localized string key (e.g. PLAYERCARDS_TITLE_FNG) and its text.
"""
import sys
import zlib
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / 'loaders'))
from xmodel import Reader  # noqa: E402


class RawError(ValueError):
    pass


def _inflate(data, size, name):
    out = zlib.decompress(data)
    if len(out) != size:
        raise RawError(f'{name}: inflates to {len(out)} bytes, the asset gives {size}')
    return out


def rawfile(view, h):
    r = Reader(view)
    R = 'RawFile'
    name = view.cstr(r.u(R, 'name', h))
    clen, n, p = r.u(R, 'compressedLen', h), r.u(R, 'len', h), r.u(R, 'buffer', h)
    if clen > 0:
        return name, _inflate(view.rd(p, clen), n, name)
    return name, view.rd(p, n) if p and n else b''


def scriptfile(view, h):
    r = Reader(view)
    S = 'ScriptFile'
    name = view.cstr(r.u(S, 'name', h))
    clen, n, bn = r.u(S, 'compressedLen', h), r.u(S, 'len', h), r.u(S, 'bytecodeLen', h)
    p, bp = r.u(S, 'buffer', h), r.u(S, 'bytecode', h)
    buf = _inflate(view.rd(p, clen), n, name) if clen > 0 else (view.rd(p, n) if p and n else b'')
    return name, buf, view.rd(bp, bn) if bp and bn else b''


def localize(view):
    """{key: text} of the zone's localized strings."""
    r = Reader(view)
    out = {}
    for k, n, h, st in view.assets('localize'):
        v = r.u('LocalizeEntry', 'value', h)
        out[view.cstr(r.u('LocalizeEntry', 'name', h))] = view.cstr(v) if v else ''
    return out
