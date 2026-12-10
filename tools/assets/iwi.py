#!/usr/bin/env python3
"""IWI images, version 8: what `images/<name>.iwi` in the archives holds (docs/assets/images.md). Every rule here is
the Store's loader:

- 1401DCF90 reads the 0x20-byte header: `IWi`, version 8 (anything else is not loaded), and requires the size for
  the chosen picmip level to be the file's size ("Image file corrupt." otherwise, through 14026B980).
- 1401DCD80 maps the format byte (+8) to a Direct3D 9 format and bytes per pixel or block, and picks the layout code:
  1401DCA20 for pixels, 1401DCC20 for DXT blocks, 1401DD130 for wavelet-compressed pixels.
- 1401DC070 counts the levels: one when the flags have 2, else one more than the doublings to the largest side.
- 1401DC1E0 picks the map type from flags & 0x30000: 0 a 2D image, 0x10000 a cube map (six faces), 0x20000 a 3D one.

Header: tag `IWi` (+0), version u8 (+3), flags u32 (+4), format u8 (+8), width, height, depth i16 (+0xA, +0xC,
+0xE), then four i32 sizes (+0x10): the file's size when 0, 1, 2 or 3 top levels are left out. The data follows the
header, the smallest level first; within a level each face in Direct3D cube face order (+X, -X, +Y, -Y, +Z, -Z:
1400B4FC0 passes the index through). A level's size is width x height x bytes per pixel, or (width+3)/4 x
(height+3)/4 x bytes per block, each side halved per level and at least 1.
"""
import struct

HEADER = 0x20
VERSION = 8
FLAG_NO_MIPS = 0x2
MAP_MASK, MAP_CUBE, MAP_3D = 0x30000, 0x10000, 0x20000

# format -> (name, D3DFORMAT, bytes per pixel or per 4x4 block, layout): 1401DCD80
FORMATS = {
    0x01: ('ARGB32', 0x15, 4, 'pixels'),            # D3DFMT_A8R8G8B8: bytes B, G, R, A
    0x02: ('RGB24', 0x16, 3, 'pixels'),             # three bytes per pixel, expanded to X8R8G8B8 with 0xFF
    0x03: ('LA16', 0x33, 2, 'pixels'),              # D3DFMT_A8L8
    0x04: ('L8', 0x32, 1, 'pixels'),                # D3DFMT_L8
    0x05: ('A8', 0x1C, 1, 'pixels'),                # D3DFMT_A8
    0x06: ('WAVELET_ARGB32', 0x15, 4, 'wavelet'),
    0x07: ('WAVELET_RGB24', 0x16, 3, 'wavelet'),
    0x08: ('WAVELET_LA16', 0x33, 2, 'wavelet'),
    0x09: ('WAVELET_L8', 0x32, 1, 'wavelet'),
    0x0A: ('WAVELET_A8', 0x1C, 1, 'wavelet'),
    0x0B: ('DXT1', 0x31545844, 8, 'blocks'),
    0x0C: ('DXT3', 0x33545844, 16, 'blocks'),
    0x0D: ('DXT5', 0x35545844, 16, 'blocks'),
    0x17: ('RGBA32F', 0x74, 16, 'pixels'),          # D3DFMT_A32B32G32R32F
    0x18: ('R32F', 0x72, 4, 'pixels'),              # D3DFMT_R32F
}


class IwiError(ValueError):
    pass


def level_count(flags, w, h, d):
    """1401DC070."""
    if flags & FLAG_NO_MIPS:
        return 1
    n, s = 1, 1
    while s < w or s < h or s < d:
        s *= 2
        n += 1
    return n


def level_size(fmt, w, h):
    _, _, unit, layout = FORMATS[fmt]
    if layout == 'blocks':
        return ((w + 3) >> 2) * ((h + 3) >> 2) * unit
    return w * h * unit


def parse(data):
    """{format, name, d3d, flags, map, width, height, depth, faces, levels, sizes, mips: [{level, face, width,
    height, offset, size}]}, largest level first, with each mip's offset in `data`. Checks that the levels fill the
    file exactly, as the loader's size check and layout require."""
    if len(data) < HEADER or data[:3] != b'IWi':
        raise IwiError('not an IWI')
    if data[3] != VERSION:
        raise IwiError(f'IWI version {data[3]}, the loader takes {VERSION}')
    flags, fmt = struct.unpack_from('<IB', data, 4)
    w, h, d = struct.unpack_from('<3h', data, 0xA)
    sizes = list(struct.unpack_from('<4i', data, 0x10))
    if fmt not in FORMATS:
        raise IwiError(f'IWI format {fmt:#x} has no case in the loader (1401DCD80)')
    if sizes[0] != len(data):
        raise IwiError(f'the header gives {sizes[0]:#x} bytes, the file has {len(data):#x} ("Image file corrupt.")')
    mt = flags & MAP_MASK
    kind = {0: '2d', MAP_CUBE: 'cube', MAP_3D: '3d'}.get(mt)
    if kind is None:
        raise IwiError(f'map type flags {mt:#x}')
    faces = 6 if kind == 'cube' else 1
    levels = level_count(flags, w, h, d)
    name, d3d, unit, layout = FORMATS[fmt]
    out = {'format': fmt, 'name': name, 'd3d': d3d, 'layout': layout, 'flags': flags, 'map': kind, 'width': w,
           'height': h, 'depth': d, 'faces': faces, 'levels': levels, 'sizes': sizes}
    if layout == 'wavelet':
        out['mips'] = []
        out['data'] = (HEADER, len(data) - HEADER)
        return out
    mips, p = [], HEADER
    for level in range(levels - 1, -1, -1):
        mw, mh = max(1, w >> level), max(1, h >> level)
        size = level_size(fmt, mw, mh)
        for face in range(faces):
            mips.append({'level': level, 'face': face, 'width': mw, 'height': mh, 'offset': p, 'size': size})
            p += size
    if p != len(data):
        raise IwiError(f'the levels end at {p:#x}, the file at {len(data):#x}')
    mips.sort(key=lambda m: (m['level'], m['face']))
    out['mips'] = mips
    return out
