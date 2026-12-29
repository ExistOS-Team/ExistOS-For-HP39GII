"""HP39gII APPS -> SYMB -> PLOT -> MATH with the real ARM926 firmware.
Compare the complete MATH + selection keys (not just calls to a solver).
A Unicorn translated block is not a hardware cycle or a wall-clock time.
"""
import argparse
import hashlib
import math
import struct
from unicorn import UC_HOOK_CODE, UC_HOOK_BLOCK
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2
from calc import Calc, ENGINE, RESULT
from keypad import KEYS, run
from fatfs import FatFs

KEYS.update(ALPHA=56, VAR=24, COMMA=48)
POINT = struct.Struct('<3B5x3d')
QUAD = 'LP X MINUS 0 DOT 1 2 3 RP X2'
GIAC = 'ALPHA RP VAR 1 ALPHA ALPHA LP ' + QUAD + ' COMMA X MINUS 0 DOT 2 5 RP'


class Meter:
    def __init__(self):
        self.cost = self.samples = 0
        self.ticks = []
        self.results = []
        self.messages = []

    def __call__(self, c, key, fb):
        if key is not None:
            self.ticks.append((key, self.cost, self.samples, bytes(c.u.mem_read(fb, 128*127))))
            self.cost = self.samples = 0
            return
        evaluate = c.sym['_ZNK10CalcEngine17evalPlotPointFastEdbPdi'] & ~1

        def block(u, pc, size, data):
            self.cost += 1
            if pc == evaluate:
                self.samples += 1

        def toast(u, pc, size, data):
            self.messages.append(bytes(u.mem_read(u.reg_read(UC_ARM_REG_R1), 64)).split(b'\0')[0])

        def analysis(u, pc, size, data):
            self.results.append(POINT.unpack(u.mem_read(u.reg_read(UC_ARM_REG_R2), POINT.size)))

        c.u.hook_add(UC_HOOK_BLOCK, block)
        for name, address in c.sym.items():
            if name.startswith('_ZN12_GLOBAL__N_1L8setToastE'):
                c.u.hook_add(UC_HOOK_CODE, toast, begin=address & ~1, end=address & ~1)
            if name.startswith('_ZN12_GLOBAL__N_1L16showPlotAnalysisE'):
                c.u.hook_add(UC_HOOK_CODE, analysis, begin=address & ~1, end=address & ~1)


def play(path, formula, keys):
    init = ('SYMB DOWN '+formula+' ENTER . PLOT . . 2 ' if formula else 'PLOT . . ')
    m = Meter()
    run(path, FatFs(), init+keys+' HOME', observe=m)
    assert len(m.ticks) == len((init+keys).split())
    return m


def bench(path, old):
    # Sampling, panning, overlay, and a complete measurement (including redraw).
    # Only compare pre-measurement frames: the label and x legitimately change.
    cases = [('', '2', lambda x: math.sin(x) + 1),
             (QUAD, '2', lambda x: x-.123),
             ('SIN 2 TIMES X RP PLUS COS X RP', '3',
              lambda x: 2*math.cos(2*x) - math.sin(x))]
    images, work, evaluations = [], [], []
    for formula, key, residual in cases:
        m = play(path, formula, 'PLUS MINUS F4 F4 BS . . MATH '+key)
        images.extend(q[-1] for q in m.ticks[:-1])
        assert m.ticks[-2][0] == 'MATH' and m.ticks[-1][0] == key
        assert m.messages[-1].startswith((b'Min~ x=', b'Max~ x=')), m.messages
        if not old:
            op, ok, abort, x, y, _ = m.results[-1]
            assert (op, ok, abort) == (int(key)-1, 1, 0)
            assert abs(residual(x)) < 1e-6, (formula, x, y)
        work.append(m.ticks[-2][1] + m.ticks[-1][1])
        evaluations.append(m.ticks[-1][2])
    print('MATH + 2/3, blocks', work, 'total', sum(work), 'RPN calls', evaluations)
    return sum(work), sum(evaluations), images


def precision(path, old=False):
    m = play(path, GIAC, 'MATH 2 . . NUM F6 MATH 6 0 DOT 2 5 ENTER MATH 5 . .')
    print('Giac min and slope', m.messages)
    if old:
        assert m.messages[-2:] == [b'Min x=0.07647 y=0.006962', b"f2'(0.25) = 0.2866"]
        return
    low, derivative = m.results
    assert low[:3] == (1, 1, 0) and abs(low[3] - .123) < 1e-8 and abs(low[4]) < 1e-14
    assert derivative[:3] == (4, 1, 0) and derivative[3] == .25
    assert abs(derivative[4] - .016129) < 1e-12 and abs(derivative[5] - .254) < 1e-8
    assert m.messages[-1] == b"f2'(0.25) ~ 0.254"
    for expr in ['ALPHA VAR MATH TIMES ALPHA ALPHA LP X RP', '1 SLASH X']:
        m = play(path, expr, 'MATH 6 0 ENTER MATH 5 .')
        assert m.messages[-1] == b'No stable slope here', m.messages
    m = play(path, '1 SLASH LP X MINUS 0 DOT 1 2 3 RP', 'MATH 3 .')
    assert m.messages[-1] == b'No stable extremum', m.messages


def cancel(path):
    c = Calc(path)
    assert c.evaluate('x:=42') == '42'
    assert c.plot('max((x-0.123)^2,x-0.25)')[:2] == (0, 0)
    begin = c.sym['_ZN10CalcEngine16beginPlotMeasureE14CalcPlotActionibddd']
    take = c.sym['_ZN10CalcEngine12takePlotRootEP14CalcRootResult']
    args = struct.pack('<3d', -6.5, 6.5, .25)
    assert c.call(begin, ENGINE, 1, 0, 0, stack=args)
    u, hits = c.u, 0
    entry = next(val for key, val in c.sym.items()
                 if key.startswith('_ZN11CalcMeasure6invokeIZN10CalcEngine14runPlotRootJob'))

    def pause(uc, address, size, opaque):
        nonlocal hits
        hits += 1
        if hits == 17:
            uc.emu_stop()

    h = u.hook_add(UC_HOOK_CODE, pause, begin=entry&~1, end=entry&~1)
    u.ctl_flush_tb()
    u.context_restore(c.saved)
    u.reg_write(UC_ARM_REG_R0, 1)
    u.emu_start(u.reg_read(UC_ARM_REG_LR), c.sym['xQueueSemaphoreTake'] & ~1, timeout=15_000_000)
    assert hits == 17
    paused, pc = u.context_save(), u.reg_read(UC_ARM_REG_PC)
    u.hook_del(h)
    c.call(c.sym['_ZN10CalcEngine12abortCurrentEv'], ENGINE)
    u.context_restore(paused)
    c.worker(pc | (entry & 1))
    assert c.call(take, ENGINE, RESULT)
    assert POINT.unpack(c.u.mem_read(RESULT, POINT.size))[:3] == (1, 0, 1)
    assert c.call(begin, ENGINE, 4, 0, 0, stack=args)
    c.worker()
    assert c.call(take, ENGINE, RESULT)
    r = POINT.unpack(c.u.mem_read(RESULT, POINT.size))
    assert r[:3] == (4, 1, 0) and abs(r[-1]-.254) < 1e-8, r
    assert c.evaluate('ans') == '42' and c.evaluate('x') == '42'
    c.shutdown()


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('--baseline')
    cli.add_argument('elf')
    args = cli.parse_args()
    new, n, frames = bench(args.elf, False)
    precision(args.elf)
    cancel(args.elf)
    if args.baseline:
        old, k, before = bench(args.baseline, True)
        assert before == frames
        assert 2 * new < old and 3 * n < k
        precision(args.baseline, True)
    print('PASS Plot measures, stability guards and cancellation,', len(frames),
          'pre-measurement frames', hashlib.sha256(b''.join(frames)).hexdigest()[:16])
