#!/usr/bin/env python3
"""Pair single player's code with multiplayer's (tools/match/parallel.py): the zone loaders, for the stand-ins'
addresses in iw5sp_ship (stand_ins.for_build) and as the evidence that the two builds load zones with the same code;
and the functions the readers translate or test against, for their addresses and tables there (stand_ins.pair).

    python3 tools/assets/loaders/pair_builds.py <iw5mp_ship.exe> <iw5sp_ship.exe>
        -> analysis/iw5sp_ship/match/parallel.tsv

Loader seeds: DB_LoadXFile (1400F4F30 = 14008E700, both found by the IWff0100/IWffu100 magic they compare
against); the rest of multiplayer's Load_PathData after the call single player adds (1400FC056 = 14009576E; docs/
assets/single-player.md); the node tree loader both Load_PathDatas call last (1401056D0 = 14009EDF0: the walk of
Load_PathData stops at a reordered loop increment before reaching that call). Walked: the translated set
(stand_ins.TRANSLATED_*); paired but not walked: the stand-ins SL_GetStringOfSize and the thread-priority calls
(stand_ins.SKIPPED), which are not the game's code in either engine. DB_LinkXAssetEntry, DB_FindXAssetHeader and
the file layer are walked for their pairs and differ (the asset name hash's seed; the unsigned zones' file layer),
which the stand-ins and fastfile.py account for.

Reader seeds (READERS): each found as the one single-player function of the same size (analysis/<build>/
functions.tsv) whose code is multiplayer's with only addresses changed (parallel.find), then walked alone for the
tables it reads.
"""
import csv
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'match'))
import parallel  # noqa: E402
import stand_ins as S  # noqa: E402

ROOT = Path(__file__).resolve().parents[3]
OUT = ROOT / 'analysis' / 'iw5sp_ship' / 'match' / 'parallel.tsv'
SEEDS = [(0x1400F4F30, 0x14008E700), (0x1400FC056, 0x14009576E), (0x1401056D0, 0x14009EDF0)]
READERS = {
    0x1401DCD80: 'IWI format -> D3D9 format (docs/assets/images.md)',
    0x1401DD130: 'wavelet decode, per level and face',
    0x1401DD6A0: 'wavelet decode, one level (tests/assets/test_images.py)',
    0x1401DD560: 'wavelet decode, one code',
    0x1403495F0: 'XAnimCalcParts, byte frame indices (tests/assets/test_xanims.py)',
    0x14034A7F0: 'XAnimCalcParts, u16 frame indices',
    0x14034EA00: 'the root motion delta, 2D quaternion',
    0x14034E8E0: 'the root motion delta, quaternion',
}


def sizes(build):
    with open(ROOT / 'analysis' / build / 'functions.tsv') as f:
        return [(int(r['va'], 16), int(r['size'])) for r in csv.DictReader(f, delimiter='\t')]


def main():
    a, b = parallel.Exe(sys.argv[1]), parallel.Exe(sys.argv[2])
    within = list(S.TRANSLATED_RANGES) + [(x, x + 1) for x in sorted(S.TRANSLATED_OUTSIDE)]
    within += [(x, x + 1) for x, _ in SEEDS[1:]]
    seeds = list(SEEDS)
    mp_size = dict(sizes('iw5mp_ship'))
    sp = sizes('iw5sp_ship')
    for va, what in READERS.items():
        found = parallel.find(a, b, va, [x for x, n in sp if n == mp_size[va]])
        if found is None:
            raise SystemExit(f'{va:X} ({what}): no single single-player function of its size has its code')
        seeds.append((va, found))
        within.append((va, va + 1))
    pairs, status = parallel.walk(a, b, seeds, {S.SL_GET_STRING, *S.SKIPPED}, within)
    OUT.parent.mkdir(parents=True, exist_ok=True)
    with open(OUT, 'w') as out:
        parallel.write(pairs, status, out)
    bad = [f'{va:X}' for va in READERS if status.get(va) != 'same']
    if bad:
        raise SystemExit(f'readers not the same code: {bad}')


if __name__ == '__main__':
    main()
