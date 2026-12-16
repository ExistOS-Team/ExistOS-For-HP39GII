"""ARM926 APPS -> SYMB -> PLOT -> MATH/6 (Jump) -> MATH/5 (Slope).
Count blocks inside the engine separately from the complete pair of keys.
No wall time, LCD bus or flash timing is simulated.
"""
import argparse
import hashlib
import math
import struct
from analysis import FatFs, Meter, POINT, QUAD, GIAC, run
from unicorn import UC_HOOK_BLOCK
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_R0, UC_ARM_REG_SP
from selection import MIXED


class Slope(Meter):
    def __init__(self):
        super().__init__()
        self.kernel = self.calls = self.end = self.area = 0
        self.info, self.events, self.pixels = [], [], []

    def __call__(self, c, key, fb):
        super().__call__(c, key, fb)
        if key is not None:
            assert not self.end
            self.pixels.append(self.area)
            self.area = 0
            return
        entry = next(v & ~1 for k, v in c.sym.items()
                     if k.startswith('_ZNK10CalcEngine15measureFastPlotE'))

        flush = c.sym['_ZN10UI_Display10flush_rectEiiii'] & ~1
        label = c.sym['_ZN10UI_Display17draw_text_clippedEiiihhsPKc'] & ~1

        def block(u, pc, size, data):
            if pc == flush:
                x, y, right = (u.reg_read(UC_ARM_REG_R0+i) for i in (1, 2, 3))
                bottom = c.read32(u.reg_read(UC_ARM_REG_SP))
                self.area += (right+1-x)*(bottom+1-y)
            if pc == label and u.reg_read(UC_ARM_REG_R0+2) == 3:
                ptr = c.read32(u.reg_read(UC_ARM_REG_SP)+12)
                s = bytes(u.mem_read(ptr, 64)).split(b'\0')[0]
                if s.startswith(b'f') and b' x=' in s:
                    assert 6*len(s) <= u.reg_read(UC_ARM_REG_R0+3), s
                    self.info.append((len(self.ticks), s))
            if pc == entry:
                assert not self.end
                self.end = u.reg_read(UC_ARM_REG_LR) & ~1
                self.calls += 1
                self.pointer = u.reg_read(UC_ARM_REG_R0)
            if pc == self.end:
                r = POINT.unpack(u.mem_read(self.pointer, POINT.size))
                self.events.append((len(self.ticks), r))
                self.end = 0
            if self.end:
                self.kernel += 1

        c.u.hook_add(UC_HOOK_BLOCK, block)
        c.u.ctl_flush_tb()


def probe(path, expr, x='0', deg=False):
    keys = ('F4 ' if deg else '') + 'SYMB DOWN '+expr+' ENTER . PLOT . . 2 MATH 6 '
    keys += x+' ENTER MATH 5 . .'
    m = Slope()
    run(path, FatFs(), keys+' HOME', observe=m)
    assert [k[0] for k in m.ticks[-4:]] == ['MATH', '5', '.', '.']
    assert len(m.results) == 1, (expr, m.messages, m.results)
    return m


ABS = 'ALPHA VAR MATH TIMES ALPHA ALPHA LP X RP'
BIG = ' PLUS 1 '+'0 '*15


def single(path, old=False):
    # Use the previous binary as a *counterexample* on the first five,
    # not a numerical reference. All common successful y values must match.
    cases = [('X'+BIG, '0', False, 1),
             ('X SLASH 2'+BIG, '0', False, .5),
             ('X PLUS 1 '+'0 '*10, '0', False, 1),
             ('SIN X RP PLUS 1 '+'0 '*13, '0', False, 1),
             ('SIN 9 9 9 9 9 TIMES X RP', '0', False, 99999),
             (QUAD, '0 DOT 2 5', False, .254),
             ('SIN X RP', '0', True, math.pi/180),
             ('SIN 2 TIMES X RP PLUS COS X RP', '0 DOT 2 5', False,
              2*math.cos(.5)-math.sin(.25))]
    total = kernel = 0
    values, before = [], []
    for i, (expr, key, deg, expected) in enumerate(cases):
        m = probe(path, expr, key, deg)
        op, ok, abort, x, y, d = m.results[0]
        assert (op, abort, m.calls) == (4, 0, 1) and m.events[0][1] == m.results[0]
        assert x == (.25 if 'DOT' in key else 0)
        good = ok and abs(d-expected) < 1e-12
        assert bool(good) == (not old or i >= 5), (expr, d, ok, m.messages)
        if i != 4:
            values.append(struct.pack('<d', y))
        # The menu now gives the shortcut hint. Compare its background
        # before MATH, including the actual Trace point and its coordinates.
        before.append(m.ticks[-5][-1])
        total += m.ticks[-4][1] + m.ticks[-3][1]
        kernel += m.kernel
    print('8 single slopes: kernel / MATH+5 blocks', kernel, total)
    return kernel, total, before, values


def drive(path, setup, keys):
    m, disk = Slope(), FatFs()
    run(path, disk, setup+' '+keys+' HOME', observe=m)
    assert not disk.writes and len(m.ticks) == len((setup+' '+keys).split())
    return m


def sweep(path, old=False):
    steps = 8
    keys = 'MATH 5'+' RIGHT MATH 5'*(steps-1) if old else '5'+' RIGHT'*(steps-1)+' 5'
    m = drive(path, 'PLOT . .', keys)
    assert m.calls == steps
    for _, (op, ok, abort, x, y, d) in m.events:
        assert (op, ok, abort) == (4, 1, 0)
        assert abs(d-math.cos(x)) < 1e-9 and abs(y-math.sin(x)) < 1e-14
    work = sum(t[1] for t in m.ticks[3:]), sum(m.pixels[3:])
    print('8 sin slopes with movement: keys / ARM blocks / pixels', len(keys.split()), *work)
    return m, work


def check(path, baseline):
    frames = []
    kernel, total, before, values = single(path)
    frames.extend(before)
    m, work = sweep(path)
    n = drive(path, 'PLOT . .', 'RIGHT '*7)
    assert n.calls == 0
    assert m.ticks[-1][-1] == n.ticks[-1][-1]
    assert m.ticks[2][-1] == n.ticks[2][-1]
    for live, plain in zip(m.ticks[3:-1], n.ticks[2:]):
        assert live[-1][14*128:] == plain[-1][14*128:]
        assert live[-1] != plain[-1]
        frames.append(live[-1])
    if baseline:
        prev, prev_total, old_frames, old_values = single(baseline, True)
        assert old_frames == before and old_values == values
        assert kernel*3 < prev and total < prev_total
        b, old_work = sweep(baseline, True)
        assert [r[3] for _, r in b.events] == [r[3] for _, r in m.events]
        assert work[0]*2 < old_work[0] and work[1]*2 < old_work[1]
        assert probe(baseline, ABS+BIG).messages[-1] == b"f2'(0) = 0"

    for expr in (ABS, ABS+BIG, 'SH X2 X RP', '1 SLASH X'):
        t = probe(path, expr)
        assert t.results[0][:3] == (4, 0, 0) and t.messages[-1] == b'No stable slope here'
        frames.append(t.ticks[-1][-1])
    ratio = probe(path, 'LP X MINUS 1 RP SLASH LP X PLUS 1 RP')
    assert ratio.results[0][:3] == (4, 1, 0) and abs(ratio.results[0][5]-2) < 1e-9
    for expr in (ABS, '1 SLASH X', 'SH X2 X RP'):
        t = drive(path, 'SYMB DOWN '+expr+' ENTER . PLOT . . 2 MATH 6 0 ENTER', '5 RIGHT 5')
        assert t.info[-3][1] == b"f2 x=0 f'=undef"
        # These nonsmooth/domain-limited programs use resolved, bilateral
        # differences away from the corner. Trace marks them as estimates.
        assert b"f'~" in t.info[-2][1] and b'undef' not in t.info[-2][1]
        assert b' y=' in t.info[-1][1]
        assert t.ticks[-4][-1][14*128:] == t.ticks[-3][-1][14*128:]
        frames.extend(q[-1] for q in t.ticks[-4:])

    wide = drive(path, 'SYMB DOWN X X2 ENTER . PLOT . . 2 MATH 6 NEG 0 DOT 0 0 0 1 2 3 4 5 ENTER',
                 '5 SH SH 5')
    assert wide.info[-3][1] == b"f2 x=-0.000123 f'=-0.000247"
    assert wide.ticks[-4][-1] == wide.ticks[-2][-1]
    assert wide.ticks[-5][-1] == wide.ticks[-1][-1]
    frames.extend(q[-1] for q in wide.ticks[-5:])
    mixed = drive(path, MIXED, '5 2 1 5')
    assert mixed.calls == 2 and mixed.info[-3][1].endswith(b"f'=undef")
    assert mixed.ticks[-4][-1] == mixed.ticks[-2][-1]
    assert mixed.ticks[-5][-1] == mixed.ticks[-1][-1]
    frames.extend(q[-1] for q in mixed.ticks[-5:])
    slow = drive(path, 'SYMB DOWN '+GIAC+' ENTER . PLOT . . 2 MATH 6 0 DOT 2 5 ENTER',
                 '5 MATH 5 . . 5')
    assert slow.calls == 0 and slow.info[-2][1].endswith(b"f'=undef")
    assert slow.messages[-1] == b"f2'(0.25) = 0.254"
    frames.extend(q[-1] for q in slow.ticks[-6:])
    print('PASS', len(frames), 'slope frames, RAD/DEG, domain and Giac fallback',
          hashlib.sha256(b''.join(frames)).hexdigest()[:16])


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--baseline', help='opt29 ELF, same compiler')
    p.add_argument('elf')
    args = p.parse_args()
    check(args.elf, args.baseline)
