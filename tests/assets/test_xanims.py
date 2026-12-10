#!/usr/bin/env python3
"""Animations (docs/assets/animations.md):

1. every animation every given zone links reads with xanim.py, using every value of each of its streams exactly
   (dataByte, dataShort, dataInt, randomDataShort, randomDataByte, indices: what read() takes is the counts the
   asset gives);
2. at several times, xanim.sample gives what the Store's own XAnimCalcParts gives, run in the emulator on the same
   data with weight 1 (1403495F0 for numframes < 256, 14034A7F0 otherwise): per bone the accumulated rotation,
   translation and weights.

    python3 tests/assets/test_xanims.py <iw5mp_ship exe> <zone dir> [zone ...]
"""
import struct
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / 'tools' / 'assets'), str(ROOT / 'tools' / 'assets' / 'loaders'), str(ROOT / 'tests' / 'assets')]
import load  # noqa: E402
import test_zones  # noqa: E402
import view  # noqa: E402
import xanim  # noqa: E402

DEFAULT = ['common_mp', 'mp_seatown']
DEFAULT_SP = ['so_ied_berlin', 'berlin']   # single player's (test_zones.SP_PINS)
CALC_PARTS_BYTE, CALC_PARTS_SHORT = 0x1403495F0, 0x14034A7F0
DELTA_QUAT2, DELTA_QUAT = 0x14034EA00, 0x14034E8E0
TIMES = (0.0, 0.137, 0.5, 0.731, 0.999)
ARRAYS = [('names', 'boneCount9', 2), ('dataByte', 'dataByteCount', 1), ('dataShort', 'dataShortCount', 2),
          ('dataInt', 'dataIntCount', 4), ('randomDataShort', 'randomDataShortCount', 2),
          ('randomDataByte', 'randomDataByteCount', 1), ('randomDataInt', 'randomDataIntCount', 4),
          ('indices', 'indexCount', 2)]


class Calc:
    """XAnimCalcParts in Unicorn: the exe image, a stack and a data area (it calls nothing)."""
    DATA, STACK, RET = 0x400000000, 0x20000000, 0x1000

    def __init__(self, exe):
        import pefile
        import stand_ins
        from unicorn import Uc, UC_ARCH_X86, UC_MODE_64
        # the functions at the exe's build's addresses (single player's are multiplayer's code: stand_ins.pair)
        build = test_zones.build_of(exe)
        self.fn = {a: stand_ins.pair(build, a) for a in (CALC_PARTS_BYTE, CALC_PARTS_SHORT, DELTA_QUAT2, DELTA_QUAT)}
        pe = pefile.PE(exe, fast_load=True)
        base = pe.OPTIONAL_HEADER.ImageBase
        mu = self.mu = Uc(UC_ARCH_X86, UC_MODE_64)
        mu.mem_map(base, (pe.OPTIONAL_HEADER.SizeOfImage + 0xFFF) & ~0xFFF)
        for s in pe.sections:
            d = s.get_data()
            if d:
                mu.mem_write(base + s.VirtualAddress, d[:s.Misc_VirtualSize] if s.Misc_VirtualSize else d)
        mu.mem_map(self.STACK - 0x100000, 0x200000)
        mu.mem_map(self.DATA, 0x4000000)

    def _place(self, v, h):
        """The XAnimParts header and its arrays copied into emulator memory; the delta part and its pieces too."""
        mu = self.mu
        fields = {f.name: f.offset for f in v.L.struct('XAnimParts').fields}
        head = bytearray(v.rd(h, 0x88))
        a = v.asset('xanim', h, 0)
        p = self.DATA + 0x1000

        def put(b):
            nonlocal p
            at = p
            mu.mem_write(at, bytes(b) + b'\0' * 16)
            p = (p + len(b) + 16 + 15) & ~15
            return at
        for name, count, size in ARRAYS:
            n = a['boneCount'][9] if count == 'boneCount9' else a[count]
            src = struct.unpack_from('<Q', head, fields[name])[0]
            struct.pack_into('<Q', head, fields[name], put(v.rd(src, n * size)) if src and n else 0)
        d = struct.unpack_from('<Q', head, fields['deltaPart'])[0]
        if d:
            dp = bytearray(v.rd(d, 0x18))
            big = a['numframes'] >= 0x100
            for k, piece in enumerate(('trans', 'quat2', 'quat')):
                src = struct.unpack_from('<Q', dp, 8 * k)[0]
                if not src:
                    continue
                count, small = struct.unpack('<HB', v.rd(src, 3))
                n = count + 1
                # the piece in place (header, then frame0 or the frames struct with the key frames after it) and
                # its frames, sized as the loaders load them (docs/assets/animations.md)
                per = {'trans': 3 if small else 6, 'quat2': 4, 'quat': 8}[piece]
                if count == 0:
                    body = bytearray(v.rd(src, 8 + {'trans': 12, 'quat2': 4, 'quat': 8}[piece]))
                else:
                    head_size = 0x28 if piece == 'trans' else 0x10
                    body = bytearray(v.rd(src, head_size + n * (2 if big else 1)))
                    fp_at = 0x20 if piece == 'trans' else 8
                    fp = struct.unpack_from('<Q', body, fp_at)[0]
                    struct.pack_into('<Q', body, fp_at, put(v.rd(fp, n * per)) if fp else 0)
                struct.pack_into('<Q', dp, 8 * k, put(body))
            struct.pack_into('<Q', head, fields['deltaPart'], put(dp))
        mu.mem_write(self.DATA, bytes(head))
        return self.DATA, a, p

    def delta(self, v, h, t):
        from unicorn.x86_const import UC_X86_REG_RCX, UC_X86_REG_RSP, UC_X86_REG_R8, UC_X86_REG_R9, UC_X86_REG_XMM1
        mu = self.mu
        parts, a, p = self._place(v, h)
        rot, trans = (p + 63) & ~63, ((p + 63) & ~63) + 0x40
        mu.mem_write(rot, b'\0' * 0x80)
        quat = bool(isinstance(a['deltaPart'], dict) and a['deltaPart'].get('quat'))
        sp = self.STACK - 0x1000
        mu.mem_write(sp, struct.pack('<Q', self.RET))
        mu.reg_write(UC_X86_REG_RSP, sp)
        mu.reg_write(UC_X86_REG_RCX, parts)
        mu.reg_write(UC_X86_REG_XMM1, struct.unpack('<I', struct.pack('<f', t))[0])
        mu.reg_write(UC_X86_REG_R8, rot)
        mu.reg_write(UC_X86_REG_R9, trans)
        mu.emu_start(self.fn[DELTA_QUAT if quat else DELTA_QUAT2], self.RET)
        r = struct.unpack('<4f', bytes(mu.mem_read(rot, 16)))
        return list(r if quat else r[:2]), list(struct.unpack('<3f', bytes(mu.mem_read(trans, 12))))

    def run(self, v, h, t):
        from unicorn.x86_const import (UC_X86_REG_RCX, UC_X86_REG_RDX, UC_X86_REG_RSP, UC_X86_REG_XMM2,
                                       UC_X86_REG_XMM3)
        mu = self.mu
        parts, a, p = self._place(v, h)
        part_map = self.DATA + 0x200
        mu.mem_write(part_map, bytes(range(256)))
        out = (p + 63) & ~63
        mu.mem_write(out, b'\0' * 0x20 * 256)
        ignore = out + 0x20 * 256
        mu.mem_write(ignore, b'\0' * 32)
        sp = self.STACK - 0x1000
        mu.mem_write(sp, struct.pack('<Q', self.RET) + b'\0' * 0x20 + struct.pack('<QQ', out, ignore))
        mu.reg_write(UC_X86_REG_RSP, sp)
        mu.reg_write(UC_X86_REG_RCX, parts)
        mu.reg_write(UC_X86_REG_RDX, part_map)
        mu.reg_write(UC_X86_REG_XMM2, struct.unpack('<I', struct.pack('<f', t))[0])
        mu.reg_write(UC_X86_REG_XMM3, struct.unpack('<I', struct.pack('<f', 1.0))[0])
        mu.emu_start(self.fn[CALC_PARTS_BYTE if a['numframes'] < 0x100 else CALC_PARTS_SHORT], self.RET)
        raw = bytes(mu.mem_read(out, 0x20 * 256))
        return [struct.unpack_from('<8f', raw, 0x20 * i) for i in range(256)]


def close(a, b):
    return abs(a - b) <= 1e-4 * max(1.0, abs(a), abs(b))


def main():
    exe, dest = sys.argv[1], Path(sys.argv[2])
    build = test_zones.build_of(exe)
    names = sys.argv[3:] or (DEFAULT_SP if build == 'iw5sp_ship' else DEFAULT)
    backing = load.image(exe)
    calc = Calc(exe)
    failed = 0
    for name in names:
        data = test_zones.read(name, dest, build)
        v = view.View(load.ZoneLoad(data, backing).run())
        n = bad = samples = 0
        for aname, h in xanim.anims(v):
            if (aname or '').startswith(','):
                continue
            n += 1
            r = xanim.Anim(v, h).read()
            problems = [f'{k} uses {u} of {c}' for k, (u, c) in r['used'].items() if u != c]
            if r['numframes']:
                for t in TIMES:
                    ours = xanim.sample(r, t)
                    theirs = calc.run(v, h, t)
                    samples += 1
                    for i, (q, tr) in enumerate(ours):
                        g = theirs[i]
                        if not all(close(x, y) for x, y in zip(q, g[:4])):
                            problems.append(f't {t} part {i} rotation {q} vs {g[:4]}')
                        if tr is not None and not (all(close(x, y) for x, y in zip(tr, g[4:7])) and close(g[7], 1)):
                            problems.append(f't {t} part {i} translation {tr} vs {g[4:]}')
                        if tr is None and g[7] not in (0.0, 1.0):
                            problems.append(f't {t} part {i} translation weight {g[7]}')
                        if problems:
                            break
                    if problems:
                        break
            if isinstance(r['delta'], dict) and r['delta']:
                for t in TIMES + (1.0,):
                    rot, tr = xanim.sample_delta(r, t)
                    grot, gtr = calc.delta(v, h, t)
                    samples += 1
                    if rot is None:
                        rot = [0.0, 32767.0] if len(grot) == 2 else [0.0, 0.0, 0.0, 32767.0]
                    if not all(close(x, y) for x, y in zip(rot, grot)) or not all(close(x, y) for x, y in zip(tr, gtr)):
                        problems.append(f'delta at t {t}: {rot} {tr} vs {grot} {gtr}')
                        break
            if problems:
                bad += 1
                if bad <= 5:
                    print(f'FAIL {name}: {aname}: {problems[:2]}')
        print(f"{'ok  ' if not bad else 'FAIL'} {name}: {n} animations, {samples} samples against XAnimCalcParts")
        failed += bool(bad)
    sys.exit(1 if failed else 0)


if __name__ == '__main__':
    main()
