"""Real APPS→SYMB→PLOT→MATH→Root→NUM, plus worker root/intersection.
Pass the previous firmware of the same compiler to --baseline. Counts are
Unicorn translated blocks; not hardware cycles, IO, or battery measurements.
"""
import argparse
import hashlib
import math
import struct
from unicorn import UC_HOOK_BLOCK, UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0
from calc import Calc, ENGINE, RESULT
from analysis import POINT, QUAD, play
from table import probe


BEGIN = '_ZN10CalcEngine21beginPlotRootForSlotsEbiibddd'
TAKE = '_ZN10CalcEngine12takePlotRootEP14CalcRootResult'
EVAL = '_ZNK10CalcEngine17evalPlotPointFastEdbPdi'
PAIR = 'LP X MINUS 0 DOT 1 2 3 RP TIMES LP X MINUS 0 DOT 1 2 4 RP'
LINE = 'X MINUS 0 DOT 1 2 3'


def menu(path, old=False):
    blocks, views, calls = [], [], []
    for formula, x in [(QUAD, .123), (LINE, .123), (PAIR, .123),
                       ('X X2 MINUS 0 DOT 2 5', .5)]:
        m = play(path, formula, 'MATH 1 . NUM')
        views.extend(f[3] for f in m.ticks[:-3])  # through the open MATH overlay
        assert m.ticks[-4][0] == 'MATH' and m.ticks[-1][0] == 'NUM'
        op, found, aborted, rx, ry, _ = m.results[-1]
        assert op == 0 and not aborted
        if old:
            assert bool(found) == (formula not in (QUAD, PAIR))
        else:
            assert found and rx == x and ry == 0, (formula, rx, ry)
            assert m.messages[-1].startswith(b'Root~ x=') and m.messages[-1].endswith(b'y=0')
            assert m.ticks[-2][2] == 0  # no deferred worker pass
        blocks.append(sum(t[1] for t in m.ticks[-4:-1]))
        calls.append(sum(t[2] for t in m.ticks[-4:-1]))
    print('MATH 1 + completion tick', blocks, 'total', sum(blocks), 'fast RPN calls', calls)
    return sum(blocks), views


# Real multi-curve fixture: confirm the starter sin(x) in f1 before saving f2.
def immediate(path):
    # Do not idle before NUM. Both columns must use the verified off-pixel x.
    seq = 'SYMB ENTER ENTER DOWN '+PAIR+' ENTER . PLOT . . 2 MATH 1 NUM'
    t = probe(path, seq)
    assert t[-1].samples[:2] == [(.123, 0), (.123, 1)], t[-1].samples
    for formula in (QUAD+' PLUS 0 DOT 0 0 0 0 0 1', '1 SLASH LP '+LINE+' RP'):
        m = play(path, formula, 'MATH 1 .')
        assert m.results[-1][:3] == (0, 0, 0)
        assert m.messages[-1] == b'No root found in view'


def solve(c, near, pair=False, rev=False, pause=False):
    u = c.u
    args = struct.pack('<II3d', 0, 0, -4., 4., near)
    assert c.call(c.sym[BEGIN], ENGINE, int(pair), int(rev), int(not rev), stack=args)
    if not pause:
        c.worker()
    else:
        hits = 0

        def stop(uc, pc, size, data):
            nonlocal hits
            hits += 1
            if hits == 2:
                uc.emu_stop()

        addr = c.sym[EVAL]
        h = u.hook_add(UC_HOOK_CODE, stop, begin=addr & ~1, end=addr & ~1)
        u.ctl_flush_tb()
        u.context_restore(c.saved)
        u.reg_write(UC_ARM_REG_R0, 1)
        u.emu_start(u.reg_read(UC_ARM_REG_LR), c.sym['xQueueSemaphoreTake'] & ~1, timeout=15_000_000)
        assert hits == 2
        saved, pc = u.context_save(), u.reg_read(UC_ARM_REG_PC)
        u.hook_del(h)
        c.call(c.sym['_ZN10CalcEngine12abortCurrentEv'], ENGINE)
        u.context_restore(saved)
        c.worker(pc | (addr & 1))
    assert c.call(c.sym[TAKE], ENGINE, RESULT)
    r = POINT.unpack(u.mem_read(RESULT, POINT.size))
    assert r[0] == (3 if pair else 0) and bool(r[2]) == pause
    return r[3:5] if r[1] else None


def worker(path, old=False):
    c = Calc(path)
    cost = 0

    def block(uc, addr, size, data):
        nonlocal cost
        cost += 1

    assert c.evaluate('x:=42') == '42'
    h = c.u.hook_add(UC_HOOK_BLOCK, block)
    c.u.ctl_flush_tb()
    metrics = []
    for text, near, want in [('(x-0.123)^2', 0, .123), ('x-0.123', 0, .123),
                             ('(x-0.123)*(x-0.124)', .125, .124), ('x^2-0.25', 0, -.5),
                             ('x^2+1', 0, None), ('1/(x-0.123)', 0, None)]:
        assert c.plot(text)[:2] == (1, 0)
        cost = 0
        found = solve(c, near)
        metrics.append(cost)
        if want is None or (old and text.startswith('(')):
            assert found is None, (text, found)
        elif old:
            assert abs(found[0]-want) < 1e-8
        else:
            assert found == (want, 0), (text, found)
    c.u.hook_del(h)
    print('worker blocks: tangent, line, pair, square, no root, pole', metrics)
    if not old:
        for text, want in [('sqrt(x-0.123)', .123), ('abs(x-0.123)', .123),
                           ('-(x-0.123)^4', .123), ('(x-4)^2', 4),
                           ('(x-0.123)^2+1e-20', None), ('(x-5)^2', None)]:
            c.plot(text)
            assert solve(c, 0) == (None if want is None else (want, 0)), text
        c.plot('sqrt(1-x^2)')
        assert solve(c, 0) == (-1, 0)
        c.plot('sqrt(x-0.125)-0.5')
        assert solve(c, 0) == (.375, 0)
        c.plot('sqrt(x-0.125)+0.5')
        assert solve(c, 0) is None
        # Zero times a factor vanishes everywhere, not only at its zero.
        c.plot('0*(x-1)')
        assert solve(c, .625) == (.625, 0)
        c.plot('(x-0.123)^2+2')
        c.plot('2', slot=1)
        for rev in (False, True):
            assert solve(c, 0, pair=True, rev=rev) == (.123, 2)
        c.plot('x^2-2')
        assert abs(solve(c, 1)[0]-math.sqrt(2)) < 1e-8
        c.plot('sin(x)')
        assert abs(solve(c, 3)[0]-math.pi) < 1e-8
        assert not c.plot('max(x,1)-1.5')[0]
        assert abs(solve(c, 1)[0]-1.5) < 1e-8
        c.plot('(x-0.123)*(x-0.124)')
        assert solve(c, 0, pause=True) is None
        assert solve(c, 0) == (.123, 0)
        assert c.evaluate('ans') == c.evaluate('x') == '42'
    c.shutdown()
    return metrics


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--baseline')
    cli.add_argument('elf')
    args = cli.parse_args()
    cost, frames = menu(args.elf)
    samples = worker(args.elf)
    immediate(args.elf)
    if args.baseline:
        prev, before = menu(args.baseline, True)
        reference = worker(args.baseline, True)
        assert frames == before and cost*2 < prev
        assert sum(samples[:4])*2 < sum(reference[:4])
    print('PASS direct roots, fallback, NUM, intersection, cancel,', len(frames),
          'pre-result frames', hashlib.sha256(b''.join(frames)).hexdigest()[:16])
