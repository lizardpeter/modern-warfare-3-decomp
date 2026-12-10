#!/usr/bin/env python3
"""Sounds: aliases (snd_alias_list_t) and the audio they play, as WAV or the archive's own file
(docs/assets/sounds.md).

    python3 tools/assets/sound.py <iw5mp_ship exe> <zone.ff> [<install folder or URL>] [--wav DIR]

- An alias names its file in SoundFile (Load_SoundFile, 1400FCD40): type 1 a **loaded** sound (LoadedSound, in the
  zone), anything else a **streamed** one: `dir` and `name`, the file `sound/<dir>/<name>` in the archives (iw_11 to
  iw_19 and localized_<language>_iwNN; .wav or .mp3), which the game opens by that path.
- A loaded sound (Load_LoadedSound 1400FA5B0) holds a WAVEFORMATEX's first 0x10 bytes from +8 (format 1, PCM, on
  every one measured; channels, rate, bytes per second, block align, bits) and dataLen bytes of samples at +0x38,
  which 1403597E0 copies into the sound system's buffer: the PCM itself, no RIFF header. A loaded sound whose name
  starts with ',' is a stub (the asset another zone loaded; its fields are zero here).

`aliases(view)` gives each alias's fields (volume, pitch, distances, flags...) with its `file`; `loaded(view, h)`
the samples; `to_wav` wraps them in a RIFF header.
"""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / 'loaders'))
from xmodel import Reader  # noqa: E402


def loaded(view, header):
    r = Reader(view)
    L = 'LoadedSound'
    out = {k: r.u(L, k, header) for k in ('wFormatTag', 'nChannels', 'nSamplesPerSec', 'nAvgBytesPerSec',
                                         'nBlockAlign', 'wBitsPerSample', 'dataLen')}
    out['name'] = view.cstr(r.u(L, 'name', header))
    p = r.u(L, 'data', header)
    out['data'] = view.rd(p, out['dataLen']) if p and out['dataLen'] else b''
    return out


def to_wav(s):
    fmt = struct.pack('<HHIIHH', s['wFormatTag'], s['nChannels'], s['nSamplesPerSec'], s['nAvgBytesPerSec'],
                      s['nBlockAlign'], s['wBitsPerSample'])
    data = s['data']
    return (b'RIFF' + struct.pack('<I', 4 + 8 + len(fmt) + 8 + len(data)) + b'WAVE' + b'fmt ' +
            struct.pack('<I', len(fmt)) + fmt + b'data' + struct.pack('<I', len(data)) + data)


def sound_file(view, p):
    """A SoundFile at p: {'loaded': name} or {'streamed': 'sound/dir/name'} (None for a null pointer)."""
    if not p:
        return None
    kind = view.rd(p, 1)[0]
    if kind == 1:
        h = view.u64(p + 8)
        return {'loaded': view.asset_name('loaded_sound', h) if h else None}
    d, n = view.u64(p + 8), view.u64(p + 0x10)
    return {'streamed': f"sound/{view.cstr(d) if d else ''}/{view.cstr(n) if n else ''}"}


def aliases(view):
    """[{alias fields..., 'file', 'list'}] for every alias of every alias list in the zone's asset list. Fields are
    read per alias from memory (an alias list's entries share sound files and curves, which a view of the list
    shows once)."""
    r = Reader(view)
    A = 'snd_alias_t'
    size = r.L.sizeof(('struct', A))
    scalars = [f.name for f in r.L.struct(A).fields if f.type[0] != 'ptr']
    out = []
    for k, n, h, st in view.assets('sound'):
        head, count = r.u('snd_alias_list_t', 'head', h), r.u('snd_alias_list_t', 'count', h)
        for i in range(count if head else 0):
            a = head + i * size
            e = {'list': n}
            for name in ('aliasName', 'subtitle', 'secondaryAliasName', 'chainAliasName', 'mixerGroup'):
                p = r.u(A, name, a)
                e[name] = view.cstr(p) if p else None
            for name in scalars:
                e[name] = r.u(A, name, a)
            e['file'] = sound_file(view, r.u(A, 'soundFile', a))
            c = r.u(A, 'volumeFalloffCurve', a)
            e['volumeFalloffCurve'] = view.asset_name('sndcurve', c) if c else None
            sm = r.u(A, 'speakerMap', a)
            e['speakerMap'] = view.cstr(view.u64(sm + 8)) if sm and view.u64(sm + 8) else None
            out.append(e)
    return out


def loaded_sounds(view):
    seen = set()
    for t, h in view.z.linked:
        if t == 13 and h not in seen:
            seen.add(h)
            yield view.asset_name('loaded_sound', h), h


def main():
    import argparse
    import fastfile
    import load
    from view import View
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('exe')
    ap.add_argument('zone')
    ap.add_argument('--wav')
    a = ap.parse_args()
    with open(a.zone, 'rb') as f:
        _, data = fastfile.read_zone(f.read(), Path(a.zone).stem)
    v = View(load.ZoneLoad(data, load.image(a.exe)).run())
    al = aliases(v)
    print(f'{len(al)} aliases, {sum("loaded" in (x.get("file") or {}) for x in al)} loaded, '
          f'{sum("streamed" in (x.get("file") or {}) for x in al)} streamed')
    for name, h in loaded_sounds(v):
        if name.startswith(','):
            continue
        s = loaded(v, h)
        if a.wav:
            p = Path(a.wav) / name
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_bytes(to_wav(s))


if __name__ == '__main__':
    main()
