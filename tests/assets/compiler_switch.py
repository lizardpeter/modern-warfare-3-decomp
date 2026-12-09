#!/usr/bin/env python3
"""The C compiler's `switch` (tools/assets/loaders/compiler.py) against C's rules, on the shapes Ghidra writes.

    python3 tests/assets/compiler_switch.py

C enters a switch at the case equal to the value, or at `default` (wherever it is written) when none is, and falls
through from there. Ghidra often writes `default:` first. The compiler used to run a first-written default whatever
the value, which made a stream loader shaped like BO2 Store's Load_Stream read the file for a block it zero-fills
(docs/assets/loader-translation.md, "Found while porting").
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 'tools' / 'assets' / 'loaders'))
from c_model import Mem  # noqa: E402
from compiler import Machine  # noqa: E402

SOURCE = {
    # default first, then a two-label case and a case that falls through into the next (the Load_Stream shape)
    0x140000000: '''
int FUN_140000000(int param_1)
{
  int r;
  r = 0;
  switch(param_1) {
  default:
    r = 100;
    break;
  case 1:
  case 2:
    r = 1;
    break;
  case 3:
    r = 3;
  case 4:
    r = r + 4;
    break;
  }
  return r;
}
''',
    # no default: a value matching no case runs nothing; default in the middle falls through to the case after it
    0x140000100: '''
int FUN_140000100(int param_1)
{
  int r;
  r = 7;
  switch(param_1) {
  case 1:
    r = 1;
    break;
  }
  switch(param_1) {
  case 5:
    r = 5;
    break;
  default:
    r = r + 10;
  case 6:
    r = r + 6;
    break;
  }
  return r;
}
''',
}

CASES = [
    (0x140000000, 0, 100), (0x140000000, 9, 100), (0x140000000, 1, 1), (0x140000000, 2, 1),
    (0x140000000, 3, 7), (0x140000000, 4, 4),
    (0x140000100, 1, 17), (0x140000100, 0, 23), (0x140000100, 5, 5), (0x140000100, 6, 13),
]


def main():
    m = Machine(Mem(), SOURCE.get, {})
    bad = [(va, x, want, m.call(va, [x])) for va, x, want in CASES if m.call(va, [x]) != want]
    for va, x, want, got in bad:
        print(f'FAIL {va:X}({x}) = {got}, C gives {want}')
    print(f'{len(CASES) - len(bad)}/{len(CASES)} switch cases as C runs them')
    sys.exit(1 if bad else 0)


if __name__ == '__main__':
    main()
