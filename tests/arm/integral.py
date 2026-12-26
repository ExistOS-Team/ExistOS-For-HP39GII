"""Linked ARM926 keypad and worker probes for the signed integral.

--control optionally points to the *first working version of this feature*
with full repaints, not a prior release. Counts are translated blocks, not
clock cycles, and LCD/keyboard/RTOS are simulated.
"""
import argparse
import hashlib
import math
import struct
from analysis import Meter, GIAC
from calc import Calc, ENGINE, RESULT
from keypad import run
from fatfs import FatFs
from selection import MIXED
from unicorn import UC_HOOK_BLOCK, UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP


class Form(Meter):
    def __init__(self):
        super().__init__()
        self.status = []
        self.rect = 0
        self.area = []

    def __call__(self, c, key, fb):
        super().__call__(c, key, fb)
        if key is not None:
            self.area.append(self.rect)
            self.rect = 0
            return
        flush = c.sym['_ZN10UI_Display10flush_rectEiiii'] & ~1
        label = c.sym['_ZN10UI_Display18draw_text_centeredEiiihhsPKc'] & ~1

        def block(u, pc, size, data):
            if pc == flush:
                x, y, right = (u.reg_read(UC_ARM_REG_R0+i) for i in (1, 2, 3))
                bottom = c.read32(u.reg_read(UC_ARM_REG_SP))
                assert x <= right < 256 and y <= bottom < 127
                self.rect += (right+1-x)*(bottom+1-y)
            # The signed-integral footer has fixed horizontal geometry
            # on both old (8px) and Datum-polished (12px) fonts.
            if (pc == label and u.reg_read(UC_ARM_REG_R0+1)==17 and
                u.reg_read(UC_ARM_REG_R0+2) in (83,85) and u.reg_read(UC_ARM_REG_R0+3)==222):
                ptr = c.read32(u.reg_read(UC_ARM_REG_SP)+12)
                text = bytes(u.mem_read(ptr, 46)).split(b'\0')[0]
                assert 6*len(text) <= u.reg_read(UC_ARM_REG_R0+3)
                self.status.append(text)

        c.u.hook_add(UC_HOOK_BLOCK, block)
        c.u.ctl_flush_tb()


def drive(path, setup, keys, hold=0):
    m, disk = Form(), FatFs()
    sequence = setup+' '+keys
    run(path, disk, sequence+' HOME', hold=hold, observe=m)
    assert not disk.writes and [q[0] for q in m.ticks] == sequence.split()
    start = len(setup.split())
    m.frames = [q[-1] for q in m.ticks[start-1:]]
    m.work = sum(t[1] for t in m.ticks[start:]), sum(m.area[start:])
    return m


def second(expr):
    return 'SYMB DOWN '+expr+' ENTER . PLOT . . 2'


def bench(path, opening):
    m = drive(path, second('X X2'), opening+' F3 ENTER . F4 F5 . F6')
    assert [t[:3] for t in m.results] == [(5,1,0)]*2
    assert [r[5] for r in m.results] == [1/3, -1/3]
    assert b'~ 0.33333333' in m.status and m.status[-1] == b'~ -0.33333333'
    assert m.frames[-1] == m.frames[0]
    print(opening, 'x^2 from 0 to 1, reverse, close: ARM blocks / LCD pixels', *m.work)
    return m


def worker(path):
    c = Calc(path)
    assert c.evaluate('x:=17') == '17' and c.evaluate('23') == '23'
    begin = c.sym['_ZN10CalcEngine16beginPlotMeasureE14CalcPlotActionibddd']
    take = c.sym['_ZN10CalcEngine12takePlotRootEP14CalcRootResult']
    args = lambda a,b: struct.pack('<3d',a,b,.25)
    calls = 0
    counts = []

    def tick(u, pc, size, data):
        nonlocal calls
        calls += 1

    address = next(v & ~1 for k,v in c.sym.items() if k.startswith(('_ZL14evalRpnProgram','_Z14evalRpnProgram')))
    c.u.hook_add(UC_HOOK_CODE, tick, begin=address, end=address)
    c.u.ctl_flush_tb()

    def test(expr, a, b, expected, deg=False):
        nonlocal calls
        assert c.plot(expr)[:2] == (1,0)
        assert c.call(begin, ENGINE, 5, 0, int(deg), stack=args(a,b))
        assert not c.call(begin, ENGINE, 5, 0, int(deg), stack=args(a,b))
        calls = 0
        c.worker()
        assert c.call(take, ENGINE, RESULT)
        action, found, abort, status, value = struct.unpack('<4B20xd',c.u.mem_read(RESULT,32))
        assert action == 5 and not abort and calls <= 1907
        if expected is None:
            assert not found and status and value == 0, (expr,status,value)
        else:
            assert found and not status and abs(value-expected) < 1e-10, (expr,status,value)
        counts.append(calls)

    test('x^2', 0.,1.,1/3)
    test('sin(x)', 0.,math.pi,2.)
    test('sin(x)', 180.,0.,-360/math.pi,True)
    test('sqrt(1-x^2)',-1.,1.,math.pi/2)
    test('x',.25,.25,0.)
    test('1/x',0.,0.,None)
    test('1/(1+1e8*(x-.123)^2)',0.,1.,(math.atan(8770.)+math.atan(1230.))/1e4)
    for expr in ('1/(x-.123)', '1/(x-.5000000001)', '1/(x-.125)^2', 'sin(2048*pi*x)',
                 'exp(-1e8*(x-.123)^2)', '1/sin(3*x-.123)', 'tan(x)'):
        test(expr,0.,1.,None)
    assert counts[:3] == [17,17,17], counts
    assert c.evaluate('Ans') == '23' and c.evaluate('x') == '17'
    assert c.call(c.sym['_ZN10CalcEngine10beginResetEv'], ENGINE)
    c.worker()
    assert c.call(c.sym['_ZN10CalcEngine13takeResetDoneEv'], ENGINE)
    assert not c.call(begin, ENGINE, 5, 0, 0, stack=args(0.,1.))
    test('x^3',0.,1.,.25)
    print('worker samples', counts, 'Ans, x, mailbox and reset OK')
    c.shutdown()


def check(path, control):
    worker(path)
    old = bench(control, 'MATH 9') if control else None
    menu = bench(path, 'MATH 9')
    direct = bench(path, '9')
    assert direct.frames[1:] == menu.frames[2:]
    assert direct.work[0] < menu.work[0]
    if old:
        # New pending message no longer leaves a second plot banner sticking
        # out of the form. Keep byte-for-byte matching outside the title and
        # result-footer text bands, whose shared line height is intentional.
        for i in (0,9):
            assert old.frames[i] == menu.frames[i], i
        unchanged = (slice(0,27*128),slice(39*128,83*128),slice(95*128,127*128))
        for i in (2,3,5,6,8):
            for rows in unchanged:
                assert old.frames[i][rows] == menu.frames[i][rows], (i,rows)
        assert menu.work[0]*2 < old.work[0]
    frames = list(menu.frames)
    up = drive(path, second('X X2'), 'MATH UP ENTER F3 ENTER . F6')
    assert up.status[-1] == b'~ 0.33333333'
    frames += up.frames

    # Pause at the 73rd sin() during a real worker request. A queued
    # navigation key must not mutate bounds; ON cancels and Run works again.
    wait = drive(path, 'PLOT . .', '9 ENTER DOWN ON . F3 F5 . F6', hold=2)
    assert wait.results[0][:3] == (5,0,1) and b'Cancelled' in wait.status
    assert wait.status[-1] == b'~ 0.45969769' and wait.frames[-1] == wait.frames[0]
    frames += wait.frames
    for expr, error in [('1 SLASH X', b'Domain error or pole'),
                        ('1 SLASH LP X MINUS 0 DOT 1 2 3 RP', b'Unresolved: check bounds')]:
        m = drive(path, second(expr), '9 F3 ENTER . F6')
        assert m.results[0][:3] == (5,0,0) and m.status[-1] == error
        assert m.frames[-1] == m.frames[0]
        frames += m.frames

    for setup, error in [(MIXED+' 2', b'Use explicit y=f(x)'),
                         (second(GIAC), b'Use Calc int(expr,x,a,b)')]:
        m = drive(path, setup, '9')
        assert not m.results and m.messages[-1] == error
        frames += m.frames
    t = drive(path, 'F4 PLOT . .', '9 F3 DOWN F1 1 8 0 ENTER . F6')
    assert abs(t.results[0][5]-360/math.pi) < 1e-11
    frames += t.frames

    setup = second('X')+' MATH 6 0 DOT 2 5 ENTER 5'
    trace = drive(path, setup, '9 F1 ENTER F3 DOWN F2 ENTER . UP F2 ENTER . F6 NUM')
    assert b'Invalid bounds' in trace.status and trace.status[-1] == b'~ 0'
    assert [r[5] for r in trace.results] == [.03125,0.]
    assert trace.frames[0] == trace.frames[-2]
    assert trace.frames[-1] == drive(path, setup, 'NUM').frames[-1]
    frames += trace.frames
    print('PASS', len(frames), 'integral frames: signed, reversed, cancellation and NUM',
          hashlib.sha256(b''.join(frames)).hexdigest()[:16])


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('--control', help='optional initial full-repaint ELF, same compiler')
    p.add_argument('elf')
    args = p.parse_args()
    check(args.elf, args.control)
