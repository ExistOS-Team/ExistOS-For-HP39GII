"""APPS -> Calc, latest-answer F<>D and an interrupted live DEC sum.
Only the LCD body and deliberate mode/soft-key changes differ from opt26.
All counters are from the linked ARM code; no hardware timing assumption.
"""
import argparse
import hashlib
import io
import json
from contextlib import redirect_stdout
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2
from editor import replay
from fatfs import FatFs, snapshot
from keypad import run, KEYS
from numeric import Calc, begin, take

KEYS.update(ABC=26)
THIRD = '1 SLASH 3 ENTER . . '
HALF = '1 SLASH 2 ENTER . . '
DEC = 'SH HOME DOWN RIGHT F6 '
H = '/calc_history.txt'
CFG = '/existos_config.json'
E3 = b'E\t1/3\t1/3\t0.333333333333\n'
A3 = b'A\t1/3\t0.333333333333\t1/3\n'
E2 = b'E\t1/2\t1/2\t0.5\n'
frames = []


def session(path, keys, v, *, hold=0, skip=0, pause_at=("sin",73)):
    requests, changes = [], []

    def observe(c, key, fb):
        if key is None:
            def request(u, pc, size, unused):
                expr = bytes(u.mem_read(u.reg_read(UC_ARM_REG_R1), 192)).split(b'\0')[0]
                requests.append((expr, u.reg_read(UC_ARM_REG_R2)))
            def change(u, pc, size, unused):
                changes.append(u.reg_read(UC_ARM_REG_R0))

            for name, hook in (('_ZN10CalcEngine9beginEvalEPKcbb', request),
                               ('_ZN10CalcEngine17beginEquationEvalEPKcbbS1_S1_', request),
                               ('config_set_calc_approx', change)):
                if name not in c.sym:
                    continue
                addr = c.sym[name] & ~1
                c.u.hook_add(UC_HOOK_CODE, hook, begin=addr, end=addr)
        else:
            frames.append(bytes(c.u.mem_read(fb, 128*127)))

    f = run(path, v, keys+' HOME', settings=True, observe=observe, hold=hold, hold_skip=skip, pause_at=pause_at)
    return requests, changes, f


def keypad(path):
    for natural in (False, True):
        t, h = replay(path, THIRD+'F3 F3 ABC 3 TIMES SH ENTER ENTER . .', natural)
        assert h == snapshot(1, E3+b'E\t3*ans\t1\n')
        frames.extend(x.frame for x in t)
        assert t[5].frame == t[7].frame != t[6].frame == t[8].frame
        for k in (6, 7, 8):
            assert t[5].frame[:14*128] == t[k].frame[:14*128]
            assert t[5].frame[93*128:] == t[k].frame[93*128:]
        assert not t[5].pixels and not t[-1].pixels
    # Copying inserts the displayed literal. It does not mutate Ans.
    for chord, expected in [
            ('UP F2', b'E\t0.333333333333\t0.333333333333\n'),
            ('UP SH ENTER', b'E\t0.333333333333\t0.333333333333\n'),
            ('SH LP SH RP', b'E\t0.333333333333\t0.333333333333\n'),
            ('SH F4 F1', b'E\t0.333333333333\t0.333333333333\n'),
            ('UP F4 F2 F2 F3 F1', E3),
            ('UP F4 F2 F3 F1', E3)]:
        t, h = replay(path, THIRD+'F3 '+chord+' ENTER . .', True)
        assert h == snapshot(1, E3+expected), (chord, h)
        frames.extend(x.frame for x in t)
    # Old card can't affect the latest; deleting the latest must not
    # reactivate the old one, even when both have stored alternates.
    for chord, expected in [
            ('UP UP F3 F2', E3+E2+E3),
            ('UP F4 F4 F3 F5 F1', E3+E2+b'E\t0.5\t0.5\n'),
            ('UP F5 F3 F2', E3+E3)]:
        t, h = replay(path, THIRD+HALF+'F3 '+chord+' ENTER . .', True)
        assert h == snapshot(1, expected), (chord, h)
        frames.extend(x.frame for x in t)
    v = FatFs()
    r, m, _ = session(path, 'F3 X SH 1 1 SLASH 3 ENTER . . X SH 1 X PLUS 1 SLASH 3 ENTER . . '
                      'F3 X ENTER . . 4 F3 PLUS 1 ENTER . .', v)
    assert r == [(b'x:=1/3', 0), (b'x:=x+1/3', 0), (b'x', 0), (b'4+1', 0)] and not m
    assert v.files[H].endswith(b'E\tx\t2/3\t0.666666666667\nE\t4+1\t5\n')
    v = FatFs()
    r, m, _ = session(path, THIRD+'F3 1 SLASH ENTER . . F3 ON 1 SLASH 4 ENTER . .', v)
    assert r == [(b'1/3', 0), (b'1/', 0), (b'1/4', 0)] and not m
    assert E3+b'!\t1/\t' in v.files[H] and v.files[H].endswith(b'E\t1/4\t1/4\t0.25\n')


def settings(path):
    v = FatFs()
    r, m, _ = session(path, DEC+THIRD+'F3 UP F2 ENTER . . F3', v)
    assert r == [(b'1/3', 1), (b'1/3', 1)] and m == [1]
    assert v.files[H] == snapshot(1, A3+A3) and json.loads(v.files[CFG])['calc_approx']
    w = FatFs(v.files)
    assert session(path, 'UP F3 F6 F3', w) == ([], [], [])
    assert not w.writes and w.files == v.files
    r, m, _ = session(path, '0 DOT 7 5 ENTER . . F3 1 SLASH 7 ENTER . . F3', w)
    assert r == [(b'0.75', 1), (b'1/7', 1)] and not m
    assert w.files[CFG] == v.files[CFG]
    assert w.files['/calc_history.bak'] == snapshot(
        2, A3+A3+b'A\t0.75\t0.75\nA\t1/7\t0.142857142857\t1/7\n')
    # Pause the next real worker at sin #73. Press F3 while busy, cancel,
    # then F3 again before and after the worker yields. No hidden re-eval.
    v = FatFs()
    expr = DEC+THIRD+'F3 SH PLUS SIN X SH DOWN SH DOWN 1 SH DOWN 1 0 0 0 0 ENTER '
    r, m, f = session(path, expr+'F3 ON F3 . . F3 ON '+THIRD, v, hold=3, skip=1)
    assert r == [(b'1/3', 1), (b'sum(sin(x),x,1,10000)', 1), (b'1/3', 1)] and m == [1]
    # Computing... [ON] Cancel takes precedence over ephemeral notices.
    assert len(f) == 4 and f[0] == f[1]
    assert v.files[H] == snapshot(1, A3+A3)


def alternates(path):
    for dec in (False, True):
        c = Calc(path)
        for expr, decimal in [('1/3','0.333333333333'), ('sqrt(2)','1.41421356237'),
                              ('pi','3.14159265359'), ('sin(1)','0.841470984808')]:
            begin(c, expr, dec)
            c.worker()
            assert take(c) == ((0, decimal, expr) if dec else (0, expr, decimal))
        begin(c, '[[1/2]]', dec)
        c.worker()
        assert take(c) == ((0,'[[.5]]','[[1/2]]') if dec else (0,'[[1/2]]','[[0.5]]'))
        begin(c, '[1/2,1/3]', dec)
        c.worker()
        assert take(c) == ((0,'[.5,.333333333]','[1/2,1/3]') if dec else
                            (0,'[1/2,1/3]','[0.5,0.333333333333]'))
        # A bounded large exact ratio has a live decimal preview. DEC
        # must not manufacture an exact alternate by reversing a float.
        begin(c, '10^40/3', dec)
        c.worker()
        assert take(c) == ((0, '3.33333333333e39', '') if dec else
                           (0, str(10**40)+'/3', '3.33333333333e39'))
        for expr in ('0.75','1.0*1/3','1+i','[1/2,i]','1/0','x','1e-300',
                     '10^400','10^(-400)'):
            begin(c, expr, dec)
            c.worker()
            code, text, alt = take(c)
            assert text and not alt and code == (4 if dec and '400' in expr else 0)


def toggles(path, old=False):
    keys = THIRD+'F3 '*10
    t, h = replay(path, keys, True)
    assert h == snapshot(1, E3)
    v = FatFs()
    r, m, _ = session(path, keys, v)
    assert r == [(b'1/3', 0)] and m == ([1,0]*5 if old else []), (r,m)
    ops = t[6:]
    return ([x.frame[14*128:93*128] for x in ops],
            (sum(x.work for x in ops), sum(x.pixels for x in ops), len(m)))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline')
    parser.add_argument('elf')
    a = parser.parse_args()
    with redirect_stdout(io.StringIO()):
        keypad(a.elf)
        settings(a.elf)
        alternates(a.elf)
        fresh, work = toggles(a.elf)
        if a.baseline:
            old, before = toggles(a.baseline, old=True)
            assert old == fresh
    print('10 F3 keys: ARM blocks, LCD pixels, mode-set calls:', before if a.baseline else '-', '->', work)
    print('PASS F<>D, Ans, variable, settings, copy, archive, cancel and errors',
          len(frames), 'frames', hashlib.sha256(b''.join(frames)).hexdigest()[:16])
