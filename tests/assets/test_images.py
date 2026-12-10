#!/usr/bin/env python3
"""Images (docs/assets/images.md):

1. with --all, every `images/*.iwi` in the archives parses (iwi.py: version 8, a format the loader has a case for,
   the size for picmip 0 equal to the file's, the levels filling the file exactly) (23,894 files, 7.1 GB: run it on
   a local install);
2. every wavelet IWI (the 23 of WAVELET_IWIS, which --all also finds) decodes the same with image.decode_wavelet as
   with the Store's own decoder, 1401DD6A0, run in the emulator level by level and face by face the way 1401DD130
   runs it (the same state, the same buffers);
3. every image the given zones link resolves to pixels: a file image to its IWI, a built-in to the data its zone
   carries (load.py `textures`: the built-ins and a map's lightmaps, reflection probes and outdoor map), a stub to
   one of those.

    python3 tests/assets/test_images.py <iw5mp_ship exe> <install folder or URL> <zone dir> [--all] [zone ...]
"""
import collections
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools' / 'assets'), str(ROOT / 'tools' / 'assets' / 'loaders'), str(ROOT / 'tests' / 'assets')]
import image  # noqa: E402
import iwd  # noqa: E402
import iwi  # noqa: E402
import load  # noqa: E402
import test_zones  # noqa: E402
import view  # noqa: E402

DECODE_LEVEL = 0x1401DD6A0
DEFAULT = ['code_post_gfx_mp', 'ui_mp']
DEFAULT_SP = ['code_post_gfx', 'ui']   # single player's (test_zones.SP_PINS)
# every wavelet-format IWI in the archives (found by --all on the full install)
WAVELET_IWIS = [
    'images/civilian1_suit_bottom_clr.iwi', 'images/civilian1_suit_top_clr.iwi', 'images/cuc_dubai_sculpture.iwi',
    'images/dub_spotlight_beam_spt_lit.iwi', 'images/floodlight_beam.iwi', 'images/icbm_rollupdoor_bump#0.iwi',
    'images/lightbeam_occluded_atlas.iwi', 'images/logo_cod2.iwi', 'images/ny_harbor_ocean2_nml.iwi',
    'images/ny_harbor_ocean_displacement_xenon.iwi', 'images/ny_harbor_sub_interior_nml_disp_xenon.iwi',
    'images/ny_harbor_water_carrier_nml.iwi', 'images/paris_wood_roof_damaged_col.iwi',
    'images/pb_light_dry_grass_col#0.iwi', 'images/spotlight_beam.iwi', 'images/spotlight_beam_headlight.iwi',
    'images/sun_flare_marksman.iwi', 'images/tornado_spiral.iwi', 'images/wood_split_log_brown_col.iwi',
    'images/wood_split_log_dark_col.iwi', 'images/wood_split_log_gray_col.iwi',
    'images/~paris_wood_roof_damaged_spc-~ee20aca5.iwi', 'images/~wood_split_log_spc-rgb&wood_~4ec2da43.iwi']


class Decoder:
    """1401DD6A0 in Unicorn: only the exe image, a stack and a buffer area (it calls nothing but 1401DD560)."""
    BUF, STACK, RET = 0x400000000, 0x20000000, 0x1000

    def __init__(self, exe):
        import pefile
        import stand_ins
        from unicorn import Uc, UC_ARCH_X86, UC_MODE_64
        # at the exe's build's address (single player's decoder is multiplayer's code: stand_ins.pair)
        self.decode_level = stand_ins.pair(test_zones.build_of(exe), DECODE_LEVEL)
        pe = pefile.PE(exe, fast_load=True)
        base = pe.OPTIONAL_HEADER.ImageBase
        mu = self.mu = Uc(UC_ARCH_X86, UC_MODE_64)
        mu.mem_map(base, (pe.OPTIONAL_HEADER.SizeOfImage + 0xFFF) & ~0xFFF)
        for s in pe.sections:
            d = s.get_data()
            if d:
                mu.mem_write(base + s.VirtualAddress, d[:s.Misc_VirtualSize] if s.Misc_VirtualSize else d)
        mu.mem_map(self.STACK - 0x100000, 0x200000)
        mu.mem_map(self.BUF, 0x10000000)

    def decode(self, data, info):
        """The levels as 1401DD130 makes them: one buffer per face of width x height x stride, each level written at
        the buffer's end, the level below passed as its prediction."""
        from unicorn.x86_const import UC_X86_REG_RCX, UC_X86_REG_RDX, UC_X86_REG_R8, UC_X86_REG_RSP
        mu = self.mu
        channels = iwi.FORMATS[info['format']][2]
        stride = 4 if channels == 3 else channels
        w0, h0 = info['width'], info['height']
        full = w0 * h0 * stride
        src = self.BUF
        mu.mem_write(src, data[iwi.HEADER:] + b'\0' * 8)
        state = src + ((len(data) + 0xFFF) & ~0xFFF)
        mu.mem_write(state, struct.pack('<HHIQiiiiiB3x', 0, 0, 0, src, w0, h0, channels, stride, 0, 0))
        bufs = [state + 0x1000 + k * ((full + 0xFFF) & ~0xFFF) for k in range(info['faces'])]
        prev = [0] * info['faces']
        out = []
        for level in range(info['levels'] - 1, -1, -1):
            for face in range(info['faces']):
                w, h = max(1, w0 >> level), max(1, h0 >> level)
                dst = bufs[face] + full - w * h * stride
                mu.mem_write(state + 0x20, struct.pack('<i', level))
                sp = self.STACK - 0x1000
                mu.mem_write(sp, struct.pack('<Q', self.RET))
                mu.reg_write(UC_X86_REG_RSP, sp)
                mu.reg_write(UC_X86_REG_RCX, prev[face])
                mu.reg_write(UC_X86_REG_RDX, dst)
                mu.reg_write(UC_X86_REG_R8, state)
                mu.emu_start(self.decode_level, self.RET)
                out.append({'level': level, 'face': face, 'data': bytes(mu.mem_read(dst, w * h * stride))})
                prev[face] = dst
        out.sort(key=lambda m: (m['level'], m['face']))
        return out


def main():
    args = [a for a in sys.argv[1:] if a != '--all']
    every = '--all' in sys.argv
    exe, where, dest = args[0], args[1], Path(args[2])
    build = test_zones.build_of(args[0])
    names = args[3:] or (DEFAULT_SP if build == 'iw5sp_ship' else DEFAULT)
    failed = 0
    backing = load.image(exe)
    fs = iwd.Iwd(where, build=backing.build)
    tables = image.wavelet_tables(backing)

    # 1, 2
    formats = collections.Counter()
    wavelets, dec = 0, Decoder(exe)
    paths = sorted(p for p in fs.files if p.endswith('.iwi')) if every else WAVELET_IWIS
    for path in paths:
        data = fs.read(path)
        try:
            info = iwi.parse(data)
        except iwi.IwiError as e:
            print(f'FAIL {path}: {e}')
            failed += 1
            continue
        formats[info['name']] += 1
        if info['layout'] == 'wavelet':
            wavelets += 1
            ours = image.decode_wavelet(data, info, tables)
            theirs = dec.decode(data, info)
            if [m['data'] for m in ours] != [m['data'] for m in theirs]:
                print(f'FAIL {path}: wavelet decoding differs from 1401DD6A0')
                failed += 1
    if every and wavelets != len(WAVELET_IWIS):
        print(f'FAIL {wavelets} wavelet IWIs, WAVELET_IWIS lists {len(WAVELET_IWIS)}')
        failed += 1
    print(f"{'ok  ' if not failed else 'FAIL'} {sum(formats.values())} IWIs parse: "
          + ', '.join(f'{k} {v}' for k, v in sorted(formats.items())))
    print(f'     {wavelets} wavelet IWIs decoded as 1401DD6A0 decodes them')

    # 3
    zones = []
    for name in names:
        data = test_zones.read(name, dest, build)
        zones.append((name, view.View(load.ZoneLoad(data, backing).run())))
    images = image.Images(fs, [v for _, v in zones], tables)
    for name, v in zones:
        got, bad = collections.Counter(), 0
        seen = set()
        for t, h in v.z.linked:
            if t != 10 or h in seen:
                continue
            seen.add(h)
            d = v.asset('image', h, 1)
            k = image.kind(d, v.z.textures)
            try:
                img = images.read(v, h)
            except (image.ImageError, iwi.IwiError) as e:
                print(f'FAIL {name}: {e}')
                bad += 1
                continue
            got[f"{k} ({img['source'].split('/')[0]})"] += 1
            if not d['name'].startswith(',') and k == 'file' and (img['width'], img['height']) != (d['width'], d['height']) \
                    and (d['width'], d['height']) != (0, 0):
                print(f'FAIL {name}: {d["name"]}: the IWI is {img["width"]}x{img["height"]}, the zone says '
                      f'{d["width"]}x{d["height"]}')
                bad += 1
        print(f"{'ok  ' if not bad else 'FAIL'} {name}: " + ', '.join(f'{k} {n}' for k, n in sorted(got.items())))
        failed += bool(bad)
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
