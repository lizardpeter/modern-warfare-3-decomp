#!/usr/bin/env python3
"""Pair single player's zone-loading code with multiplayer's (tools/match/parallel.py), for the stand-ins'
addresses in iw5sp_ship (stand_ins.for_build) and as the evidence that the two builds load zones with the same code.

    python3 tools/assets/loaders/pair_builds.py <iw5mp_ship.exe> <iw5sp_ship.exe>
        -> analysis/iw5sp_ship/match/parallel.tsv

Seeds: DB_LoadXFile (1400F4F30 = 14008E700, both found by the IWff0100/IWffu100 magic they compare against), and
the rest of multiplayer's Load_PathData after the call single player adds (1400FC056 = 14009576E; docs/assets/
single-player.md), and the node tree loader both Load_PathDatas call last (1401056D0 = 14009EDF0: the walk of
Load_PathData stops at a reordered loop increment before reaching that call). Walked: the translated set (stand_ins.TRANSLATED_*); paired but not walked: the stand-ins
SL_GetStringOfSize and the thread-priority calls (stand_ins.SKIPPED), which are not the game's code in either
engine. DB_LinkXAssetEntry, DB_FindXAssetHeader and the file layer are walked for their pairs and differ (the asset
name hash's seed; the unsigned zones' file layer), which the stand-ins and fastfile.py account for.
"""
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import stand_ins as S  # noqa: E402

ROOT = Path(__file__).resolve().parents[3]
OUT = ROOT / 'analysis' / 'iw5sp_ship' / 'match' / 'parallel.tsv'
SEEDS = ['1400F4F30=14008E700', '1400FC056=14009576E', '1401056D0=14009EDF0']


def main():
    mp, sp = sys.argv[1:3]
    within = [f'{a:X}-{b:X}' for a, b in S.TRANSLATED_RANGES] + [f'{a:X}-{a + 1:X}' for a in sorted(S.TRANSLATED_OUTSIDE)]
    within += ['1400FC056-1400FC057', '1401056D0-1401056D1']
    stop = [S.SL_GET_STRING, *S.SKIPPED]
    OUT.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run([sys.executable, str(ROOT / 'tools' / 'match' / 'parallel.py'), mp, sp, *SEEDS,
                    '--within', ','.join(within), '--stop', ','.join(f'{a:X}' for a in stop), '--out', str(OUT)],
                   check=True)


if __name__ == '__main__':
    main()
