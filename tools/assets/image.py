#!/usr/bin/env python3
"""Images (GfxImage) to pixels: where an image's pixels come from, and reading them (docs/assets/images.md).

    python3 tools/assets/image.py <iw5mp_ship exe> <zone.ff> <install folder or URL> [--name N] [--dds DIR] [--png DIR]

An image a zone links is one of (its `category`, +0xA):

- **file** (category 3): Image_LoadFromFile (1401DCF90) reads `images/<name>.iwi` from the archives (iwd.py,
  iwi.py). The zone's GfxImageLoadDef has no data (resourceSize 0).
- **loaded** (categories 1 and 2: the built-ins `$white`, `$black`, `$gray`, `$black_3d`, `$black_cube`,
  `$identitynormalmap`, and a map's `*lightmap<n>_primary` (L8) and `_secondary` (A8R8G8B8), `*reflection_probe<n>`
  cube maps and `$outdoor`): the zone carries the pixels in a GfxImageLoadDef: levelCount (+0), flags (+4), the
  Direct3D 9 format (+8), resourceSize (+0xC), then the data, which Load_Texture (1401DB500) uploads face by face
  (six for a cube map), each level largest first, sized by 1401DC0A0. load.py keeps each one (`ZoneLoad.textures`,
  by name).
- **stub** (name starting with `,`): DB_LinkXAssetEntry resolves it by name to the asset another zone loaded; for
  pixels, the image of that name in the other zones given, else its file.

`Images(iwd, zones).read(view, header)` gives {name, source, d3d, format, map, width, height, depth, faces, levels,
mips: [{level, face, width, height, data}]} with the data in its Direct3D 9 format (the IWI's wavelet formats
decoded, as 1401DD130 does: `decode_wavelet`). `to_dds` writes a DDS file (every level and face), `to_rgba` the
RGBA8 pixels of one mip, `to_png` a PNG of the top level.
"""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import iwi  # noqa: E402

# D3DFORMAT -> (name, bytes per pixel or per 4x4 block, block-compressed): 1401DC0A0
D3D = {0x15: ('A8R8G8B8', 4, False), 0x16: ('X8R8G8B8', 4, False), 0x1C: ('A8', 1, False), 0x32: ('L8', 1, False),
       0x33: ('A8L8', 2, False), 0x4B: ('D3DFMT_4B', 4, False), 0x50: ('D16', 2, False), 0x70: ('G16R16F', 4, False),
       0x72: ('R32F', 4, False), 0x74: ('A32B32G32R32F', 16, False), 0x31545844: ('DXT1', 8, True),
       0x33545844: ('DXT3', 16, True), 0x35545844: ('DXT5', 16, True)}
MAP_TYPES = {3: '2d', 4: '3d', 5: 'cube'}

# The wavelet decoder's three code tables (1401DD560 reads them): 4096 entries of (value i16, bits i16), indexed by
# the next 12 bits of the stream; value -0x8000 means the value follows as a raw field.
WAVELET_TABLES = {'last': 0x140493580, 'first': 0x14048B580, 'chroma': 0x14048F580}


class ImageError(ValueError):
    pass


def level_size(d3d, w, h, d=1):
    """1401DC0A0."""
    _, unit, blocks = D3D[d3d]
    if blocks:
        return ((w + 3) >> 2) * ((h + 3) >> 2) * d * unit
    return w * h * d * unit


def kind(d, textures=()):
    """The source of an image, from its view (view.View.asset('image', ...)) and the loaded data of its zone
    (ZoneLoad.textures)."""
    name = d.get('name') or ''
    if name.startswith(','):
        return 'stub'
    if name in textures:
        return 'loaded'
    return 'file' if d.get('category') == 3 else 'none'



# --- the wavelet formats (IWI 6-10): 1401DD130, 1401DD6A0, 1401DD560 ---

class _Bits:
    """1401DD6A0's reader: a 16-bit window on an LSB-first bit stream that starts with a u16 read and refills from
    the u32 at (pointer, bit)."""

    def __init__(self, data, pos):
        self.data, self.byte, self.bit = data, pos, 0
        self.window = None

    def _u32(self):
        return int.from_bytes(self.data[self.byte:self.byte + 4].ljust(4, b'\0'), 'little')

    def start(self):
        self.window = int.from_bytes(self.data[self.byte:self.byte + 2].ljust(2, b'\0'), 'little')
        self.byte += 2

    def take(self, n):
        """Drops n bits from the window and refills it (the shifts 1401DD6A0 and 1401DD560 inline)."""
        v = self.window & ((1 << n) - 1)
        self.window = ((self.window >> n) | ((self._u32() >> self.bit) << (16 - n))) & 0xFFFF
        p = self.bit + n
        self.byte += p >> 3
        self.bit = p & 7
        return v

    def code(self, table, raw_bits, bias):
        """1401DD560."""
        value, n = table[self.window & 0xFFF]
        self.take(n & 0xFF)
        if value == -0x8000:
            value = self.take(raw_bits) - bias
        return value


def wavelet_tables(read):
    """The three tables from the exe; read(address, size) -> bytes (the exe mapped at its base; load.image's
    `build` says where they are: single player's decoder is multiplayer's code, its tables the same bytes at its
    own addresses, stand_ins.pair)."""
    sys.path.insert(0, str(Path(__file__).resolve().parent / 'loaders'))
    import stand_ins
    build = getattr(read, 'build', None) or 'iw5mp_ship'
    out = {}
    for k, a in WAVELET_TABLES.items():
        raw = read(stand_ins.pair(build, a), 0x4000)
        out[k] = [struct.unpack_from('<hh', raw, 4 * i) for i in range(4096)]
    return out


def decode_wavelet(data, info, tables):
    """The levels of a wavelet IWI as 1401DD130 uploads them: [{level, face, width, height, data}], each level's
    pixels in the format's Direct3D layout (4 bytes per pixel for the RGB and ARGB ones, alpha 0xFF for RGB)."""
    channels = iwi.FORMATS[info['format']][2]
    stride = 4 if channels == 3 else channels
    offsets = [0, 1, 2, 3]
    bits = _Bits(data, iwi.HEADER)
    started = False
    w0, h0 = info['width'], info['height']
    prev = [None] * info['faces']
    out = []
    for level in range(info['levels'] - 1, -1, -1):
        for face in range(info['faces']):
            w, h = w0 >> level, h0 >> level
            pix = bytearray(max(w, 1) * max(h, 1) * stride)
            if w < 2 or h < 2:
                # a level one pixel wide or high: its bytes as they are, one per channel (bytes, not bits: it comes
                # before the bit stream starts)
                w, h = max(w, 1), max(h, 1)
                for k in range(w * h):
                    for c in range(channels):
                        pix[k * stride + offsets[c]] = data[bits.byte]
                        bits.byte += 1
                    if stride != channels:
                        pix[k * stride + offsets[3]] = 0xFF
            else:
                if not started:
                    bits.start()
                    started = True
                base = bytearray(prev[face])
                if bits.take(1):
                    # a correction to the level below, before it predicts this one
                    for k in range(w * h // 4):
                        for c in range(channels):
                            base[k * stride + offsets[c]] = (base[k * stride + offsets[c]] +
                                                            bits.code(tables['last'], 9, 0xFF)) & 0xFF
                row = w * stride

                def put(o, p, lsb, a, b, c):
                    q = p * 2
                    pix[o] = (((c + b + a + q) >> 1) + lsb) & 0xFF
                    pix[o + stride] = ((a - c - b + q) >> 1) & 0xFF
                    pix[o + row] = ((b - c - a + q) >> 1) & 0xFF
                    pix[o + row + stride] = ((c - b - a + q) >> 1) & 0xFF
                o, src = 0, 0
                for _ in range(((h - 1) >> 1) + 1):
                    for _ in range(((w - 1) >> 1) + 1):
                        n = channels
                        if n != 1:
                            lsb = bits.take(1)
                            a, b, c = (bits.code(tables['first'], 9, 0xFF) for _ in range(3))
                            put(o + offsets[0], base[src + offsets[0]], lsb, a, b, c)
                            if n > 2:
                                for ch in (1, 2):
                                    lsb = bits.take(1)
                                    a2, b2, c2 = (v + bits.code(tables['chroma'], 10, 0x1FE) for v in (a, b, c))
                                    put(o + offsets[ch], base[src + offsets[ch]], lsb, a2, b2, c2)
                        if n == 3:
                            if stride != 3:
                                for d in (0, stride, row, row + stride):
                                    pix[o + offsets[3] + d] = 0xFF
                        else:
                            lsb = bits.take(1)
                            a, b, c = (bits.code(tables['last'], 9, 0xFF) for _ in range(3))
                            last = offsets[n - 1]
                            put(o + last, base[src + last], lsb, a, b, c)
                        o += 2 * stride
                        src += stride
                    o += row
            prev[face] = pix
            out.append({'level': level, 'face': face, 'width': max(w0 >> level, 1), 'height': max(h0 >> level, 1),
                        'data': bytes(pix)})
    # the window holds the next 16 bits: what was used ends two bytes before the reader's pointer
    end = bits.byte - (2 if started else 0)
    if end > len(data):
        raise ImageError(f'wavelet data ends at {len(data):#x}, decoding used it to {end:#x}')
    out.sort(key=lambda m: (m['level'], m['face']))
    return out


# --- images ---

class Images:
    def __init__(self, iwd=None, zones=(), tables=None):
        """iwd: an iwd.Iwd (for file images); zones: other loaded zones (view.View), searched in order for a stub's
        image; tables: wavelet_tables(), needed only for wavelet IWIs."""
        self.iwd, self.zones, self.tables = iwd, list(zones), tables

    def read(self, view, header):
        d = view.asset('image', header, 1)
        k = kind(d, view.z.textures)
        if k == 'stub':
            name = d['name'][1:]
            for v in self.zones:
                for t, h in v.z.linked:
                    if t == 10 and v.asset_name('image', h) == name:
                        return self.read(v, h)
            return self.read_file(name)
        if k == 'loaded':
            return self.read_loaded(d, view.z.textures.get(d['name']))
        if k == 'file':
            return self.read_file(d['name'])
        raise ImageError(f'{d["name"]}: category {d["category"]} with no loaded data in its zone')

    @staticmethod
    def read_loaded(d, raw):
        """A built-in image's in-zone data, as Load_Texture (1401DB500) uploads it."""
        if raw is None:
            raise ImageError(f'{d["name"]}: no loaded data in this zone')
        levels_n, flags, fmt, size = struct.unpack_from('<B3xiii', raw)
        if fmt not in D3D:
            raise ImageError(f'{d["name"]}: Direct3D format {fmt:#x}')
        mt = MAP_TYPES.get(d['mapType'], '2d')
        w, h, dd = d['width'], d['height'], d['depth']
        faces = 6 if mt == 'cube' else 1
        levels = iwi.level_count(flags, w, h, dd)
        mips, p = [], 0x10
        for face in range(faces):
            for level in range(levels):
                mw, mh, md = max(1, w >> level), max(1, h >> level), max(1, dd >> level)
                n = level_size(fmt, mw, mh, md)
                mips.append({'level': level, 'face': face, 'width': mw, 'height': mh, 'depth': md,
                             'data': raw[p:p + n]})
                p += n
        if p != 0x10 + size:
            raise ImageError(f'{d["name"]}: levels end at {p - 0x10:#x}, resourceSize {size:#x}')
        return {'name': d['name'], 'source': 'zone', 'd3d': fmt, 'format': D3D[fmt][0], 'map': mt, 'width': w,
                'height': h, 'depth': dd, 'faces': faces, 'levels': levels, 'mips': mips}

    def read_file(self, name):
        if self.iwd is None:
            raise ImageError(f'{name}: no archives given')
        path = f'images/{name}.iwi'
        data = self.iwd.read(path)
        if data is None:
            raise ImageError(f'{name}: {path} is in no archive ("Couldn\'t load image")')
        info = iwi.parse(data)
        if info['layout'] == 'wavelet':
            if self.tables is None:
                raise ImageError(f'{name}: wavelet IWI and no decoder tables given')
            mips = decode_wavelet(data, info, self.tables)
        else:
            mips = [dict(m, data=data[m['offset']:m['offset'] + m['size']]) for m in info['mips']]
            for m in mips:
                del m['offset'], m['size']
        d3d = info['d3d']
        if info['format'] == 2:
            # RGB24: 1401DCA20 expands each pixel to four bytes, the fourth 0xFF
            for m in mips:
                src = m['data']
                m['data'] = b''.join(src[i:i + 3] + b'\xff' for i in range(0, len(src), 3))
        return {'name': name, 'source': path, 'd3d': d3d, 'format': D3D[d3d][0], 'map': info['map'],
                'width': info['width'], 'height': info['height'], 'depth': info['depth'], 'faces': info['faces'],
                'levels': info['levels'], 'mips': mips}


# --- output ---

def to_rgba(img, level=0, face=0):
    """One mip as RGBA8 bytes (width x height x 4)."""
    m = next(m for m in img['mips'] if m['level'] == level and m['face'] == face)
    w, h, data, f = m['width'], m['height'], m['data'], img['d3d']
    if D3D[f][2]:
        from io import BytesIO
        from PIL import Image
        return Image.open(BytesIO(dds_bytes(dict(img, mips=[m], levels=1, faces=1)))).convert('RGBA').tobytes()
    out = bytearray(w * h * 4)
    for i in range(w * h):
        if f in (0x15, 0x16):
            b, g, r, a = data[4 * i:4 * i + 4]
            px = (r, g, b, a if f == 0x15 else 255)
        elif f == 0x32:
            px = (data[i],) * 3 + (255,)
        elif f == 0x1C:
            px = (255, 255, 255, data[i])
        elif f == 0x33:
            px = (data[2 * i],) * 3 + (data[2 * i + 1],)
        elif f == 0x72:
            v = max(0, min(255, round(struct.unpack_from('<f', data, 4 * i)[0] * 255)))
            px = (v, v, v, 255)
        elif f == 0x74:
            px = tuple(max(0, min(255, round(c * 255))) for c in struct.unpack_from('<4f', data, 16 * i))
        else:
            raise ImageError(f'no RGBA conversion for {D3D[f][0]}')
        out[4 * i:4 * i + 4] = bytes(px)
    return bytes(out)


def dds_bytes(img):
    """A DDS file of every level and face (Direct3D 9 header: a FourCC for DXT, masks for the rest)."""
    f = img['d3d']
    name, unit, blocks = D3D[f]
    w, h = img['width'], img['height']
    flags = 0x1 | 0x2 | 0x4 | 0x1000 | (0x20000 if img['levels'] > 1 else 0)
    flags |= 0x80000 if blocks else 0x8
    pitch = max(1, (w + 3) // 4) * unit if blocks else w * unit
    pf = {0x31545844: (0x4, b'DXT1', 0, 0, 0, 0, 0), 0x33545844: (0x4, b'DXT3', 0, 0, 0, 0, 0),
          0x35545844: (0x4, b'DXT5', 0, 0, 0, 0, 0),
          0x15: (0x41, b'\0' * 4, 32, 0xFF0000, 0xFF00, 0xFF, 0xFF000000),
          0x16: (0x40, b'\0' * 4, 32, 0xFF0000, 0xFF00, 0xFF, 0),
          0x32: (0x20000, b'\0' * 4, 8, 0xFF, 0, 0, 0), 0x1C: (0x2, b'\0' * 4, 8, 0, 0, 0, 0xFF),
          0x33: (0x20001, b'\0' * 4, 16, 0xFF, 0, 0, 0xFF00),
          0x72: (0x4, struct.pack('<I', 0x72), 0, 0, 0, 0, 0), 0x74: (0x4, struct.pack('<I', 0x74), 0, 0, 0, 0, 0)}
    if f not in pf:
        raise ImageError(f'no DDS pixel format for {name}')
    caps = 0x1000 | (0x400008 if img['levels'] > 1 else 0)
    caps2 = 0xFE00 if img['map'] == 'cube' else 0
    hdr = struct.pack('<4sIIIIIII44x', b'DDS ', 124, flags, h, w, pitch, 0, img['levels'])
    p = pf[f]
    hdr += struct.pack('<II4sIIIII', 32, p[0], p[1], p[2], p[3], p[4], p[5], p[6])
    hdr += struct.pack('<IIIII', caps, caps2, 0, 0, 0)
    body = b''.join(m['data'] for m in sorted(img['mips'], key=lambda m: (m['face'], m['level'])))
    return hdr + body


def to_png(img, path, face=0):
    from PIL import Image
    m = next(m for m in img['mips'] if m['level'] == 0 and m['face'] == face)
    Image.frombytes('RGBA', (m['width'], m['height']), to_rgba(img, 0, face)).save(path)


def main():
    import argparse
    import fastfile
    import iwd
    sys.path.insert(0, str(Path(__file__).resolve().parent / 'loaders'))
    import load
    from view import View
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('exe')
    ap.add_argument('zone')
    ap.add_argument('install')
    ap.add_argument('--name')
    ap.add_argument('--dds')
    ap.add_argument('--png')
    a = ap.parse_args()
    backing = load.image(a.exe)
    with open(a.zone, 'rb') as f:
        _, data = fastfile.read_zone(f.read(), Path(a.zone).stem)
    v = View(load.ZoneLoad(data, backing).run())
    images = Images(iwd.Iwd(a.install, build=backing.build), tables=wavelet_tables(backing))
    seen = set()
    for t, h in v.z.linked:
        if t != 10 or h in seen:
            continue
        seen.add(h)
        name = v.asset_name('image', h)
        if a.name and name != a.name:
            continue
        try:
            img = images.read(v, h)
        except ImageError as e:
            print(f'{name}: {e}')
            continue
        print(f'{name}: {img["format"]} {img["map"]} {img["width"]}x{img["height"]} levels {img["levels"]} '
              f'({img["source"]})')
        safe = name.strip(',').replace('$', '_').replace('*', '_').replace('~', '_').replace('#', '_')
        if a.dds:
            Path(a.dds).mkdir(parents=True, exist_ok=True)
            (Path(a.dds) / f'{safe}.dds').write_bytes(dds_bytes(img))
        if a.png:
            Path(a.png).mkdir(parents=True, exist_ok=True)
            to_png(img, Path(a.png) / f'{safe}.png')


if __name__ == '__main__':
    main()
