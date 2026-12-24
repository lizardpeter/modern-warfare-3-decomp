#!/usr/bin/env python3
"""Lay a reference source file's functions beside the Store functions in the same stretch of code, in the linker's order.

    python3 tools/match/file_order.py iw5mp_ship physics/ode/src/joint.cpp           # what lies where, and what fits
    python3 tools/match/file_order.py iw5mp_ship physics/ --check                    # identified functions only

Link-time code generation keeps the functions of one source file together and sorts them by decorated name (ASCII order of the
x64 name; the reference's 32-bit name differs only after the function's name, so it sorts the same). That turns "one of 14,220
functions" into "one of the few names between two neighbours", for functions without strings or callees too. The order alone
proves nothing: the linker leaves out what nobody calls and merges equal functions, so names are missing. What confirms a name
is the call graph (analysis/<build>/ghidra/callgraph.tsv): every identified function the Store's calls must be one that the
reference's calls, directly or through functions the Store's compiler inlined.

Without --check: each Store function between the file's first and last identified ones, its size, its name or, between two
known neighbours, the names it could have. With it: identified functions out of order, and calls the reference function can't
make. Names come from records/names.tsv and records/library.tsv. Exit status 1 if --check finds a function out of order.
"""
import csv
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
REFERENCE = "iw5mp_xenon"


def rows(path):
    with open(path, newline="") as f:
        yield from csv.DictReader(f, delimiter="\t", quoting=csv.QUOTE_NONE)


def main():
    build, prefix = [a for a in sys.argv[1:] if not a.startswith("--")][:2]
    reference = ROOT / "analysis" / REFERENCE
    decorated = {}
    for r in rows(reference / "map" / "publics.tsv"):
        decorated.setdefault(r["va"], r["name"])
    files, name_of, size, homes = defaultdict(list), {}, {}, defaultdict(set)
    for r in rows(reference / "pdb" / "functions.tsv"):
        name_of[r["va"]] = r["name"]
        size[r["name"]] = int(r["size"] or 0)
        homes[r["name"]].add(r["module_source"])
        if r["module_source"].startswith(prefix):
            files[r["module_source"]].append((decorated.get(r["va"], f"?{r['name']}@@"), r["name"]))
    calls = defaultdict(set)
    for r in rows(reference / "ghidra" / "callgraph.tsv"):
        if r["caller"] in name_of and r["callee"] in name_of:
            calls[name_of[r["caller"]]].add(name_of[r["callee"]])

    def reach(name):
        seen, todo = {name}, [name]
        while todo:
            for c in calls[todo.pop()] - seen:
                seen.add(c), todo.append(c)
        return seen

    known, target_calls = {}, defaultdict(set)
    for r in rows(ROOT / "records" / "names.tsv"):
        if r["build"] == build and r["kind"] == "function":
            known[int(r["va"], 16)] = r["name"]
    for r in rows(ROOT / "records" / "library.tsv"):
        if r["build"] == build:
            known.setdefault(int(r["va"], 16), r["name"])
    for r in rows(ROOT / "analysis" / build / "ghidra" / "callgraph.tsv"):
        target_calls[int(r["caller"], 16)].add(int(r["callee"], 16))
    inventory = sorted((int(r["va"], 16), int(r["size"] or 0)) for r in rows(ROOT / "analysis" / build / "functions.tsv"))
    strict, wrong, total = "--check" in sys.argv, 0, 0
    for file, members in sorted(files.items()):
        order = {n: i for i, (_, n) in enumerate(sorted(members))}
        names = [n for _, n in sorted(members)]
        placed = sorted((va, n) for va, n in known.items() if n in order and homes[n] == {file})
        if not placed:
            continue
        total += len(placed)
        print(f"{file}: {len(placed)} of {len(members)} identified, {placed[0][0]:08X} to {placed[-1][0]:08X}")
        last = -1
        for va, n in placed:
            if order[n] < last:
                print(f"  {va:08X} {n}: out of order")
                wrong += 1
            last = max(last, order[n])
            can = reach(n)
            odd = [known[c] for c in sorted(target_calls[va]) if c in known and known[c] in homes and known[c] not in can]
            if odd:
                print(f"  {va:08X} {n}: the reference's does not call {', '.join(odd)}")
        if strict:
            continue
        spots = [(va, order[n]) for va, n in placed]
        for va, n in inventory:
            if not placed[0][0] <= va <= placed[-1][0]:
                continue
            if va in known:
                print(f"  {va:08X} {n:5} {known[va]}")
                continue
            low = max(i for a, i in spots if a < va)
            high = min(i for a, i in spots if a > va)
            print(f"  {va:08X} {n:5} ? one of: {', '.join(f'{c} ({size[c]})' for c in names[low + 1:high]) or 'none: another file or a helper'}")
    print(f"{total} functions in {prefix}*, {wrong} out of order")
    return 1 if strict and wrong else 0


if __name__ == "__main__":
    sys.exit(main())
