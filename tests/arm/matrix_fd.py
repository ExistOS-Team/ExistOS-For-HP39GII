"""Linked APPS → Calc: matrix F<>D, no re-evaluation, mutation or new disk fields."""
import argparse
import hashlib
import io
import json
import re
from contextlib import redirect_stdout
from fatfs import PRIMARY, FatFs, snapshot
from editor import replay
from fd import A3, CFG, DEC, E3, H, KEYS, THIRD, frames, session
from numeric import Calc, begin, take

KEYS.update(COMMA=48)
MAT = 'SH 5 SH 5 1 SLASH 3 COMMA 0 SH 6 COMMA SH 5 2 COMMA 1 SLASH 2 SH 6 SH 6 ENTER . . '
X = b'[[1/3,0],[2,1/2]]'
APPROX = b'[[.333333333,0.0],[2,.5]]'
VIEW = b'[[0.333333333333,0],[2,0.5]]'
EM = b'E\t' + X + b'\t' + X + b'\n'
AM = b'A\t' + X + b'\t' + APPROX + b'\n'


def calc(c, expr, dec=False):
    begin(c, expr, dec)
    c.worker()
    return take(c)


def matrix(negative, rows=4, cols=3, divisor='3'):
    return '[' + ','.join('[' + ','.join(('-' if i*cols+j < negative else '') + '1/' + divisor
                                          for j in range(cols)) + ']' for i in range(rows)) + ']'


def engine(path):
    c = Calc(path)
    for dec in (False, True):
        exact = '[[1/3,pi],[sqrt(2),-1/3]]'
        k, p, alt = calc(c, exact, dec)
        assert k == 0 and (alt if dec else p) == exact
        assert ('[[.333333333,3.14159265],[1.41421356,-.333333333]]' if dec else
                '[[0.333333333333,3.14159265359],[1.41421356237,-0.333333333333]]') == (p if dec else alt)
        assert calc(c, 'M1:=[[1,2],[3,4]]')[0] == 0
        assert calc(c, 'L1:=[1/2,1/3]') == (0, '[1/2,1/3]', '[0.5,0.333333333333]')
        k, p, alt = calc(c, 'inv(M1)', dec)
        assert k == 0 and (alt if dec else p) == '[[-2,1],[3/2,-1/2]]'
        assert calc(c, 'ans[1,0]')[1] == ('1.5' if dec else '3/2')
        assert calc(c, 'M1') == (0, '[[1,2],[3,4]]', '')
        assert calc(c, 'L1') == (0, '[1/2,1/3]', '[0.5,0.333333333333]')
        assert calc(c, '[[1/2,1/3,1/4]]', dec)[2] == (
            '[[1/2,1/3,1/4]]' if dec else '[[0.5,0.333333333333,0.25]]')
        m = matrix(0, 5, 5, '2')
        k, p, alt = calc(c, m, dec)
        assert k == 0 and (alt if dec else p) == m and '.5' in (p if dec else alt)
        # Numeric vector trees need not be rectangular. A tagged matrix
        # still must be rectangular; no flattening or dropped cells.
        for expr, view, primary in [
                ('[[1/2],[1,2]]', '[[0.5],[1,2]]', '[[.5],[1,2]]'),
                ('[[[2],1/2]]', '[[[2],0.5]]', '[[[2],.5]]'),
                ('list[[1/2,1/3]]', 'list[[0.5,0.333333333333]]', 'list[[.5,.333333333]]')]:
            expected = (0, primary, expr) if dec else (0, expr, view)
            assert calc(c, expr, dec) == expected, (expr, dec)
        for expr in ('[1/3,i]', 'matrix[[1/2],[1,2]]', matrix(0, 9, 1), matrix(0, 1, 9),
                     '[[i,1/2]]', '[[inf,nan,1/2]]', '[[x,1/2]]', 'matrix[[[2],1/2]]',
                     '[[[[[1/2]]]]]', '[[[x],1/2]]',
                     '[[1,2],[3,4]]', '[[0.75]]'):
            k, p, alt = calc(c, expr, dec)
            assert k == 0 and p and not alt, (expr, dec, k, p, alt)
        k, p, alt = calc(c, '[[1/2,1e-309,1e-320]]', dec)
        assert k == 0 and 'e-308' in p and 'e-320' in p
        assert alt == ('' if dec else '[[0.5,1e-309,9.96036342016e-321]]')
        assert calc(c, '[[0.75,1/3]]', dec)[2] == ('' if dec else '[[0.75,0.333333333333]]')
    assert calc(c, '[[1/2,10^(-309)]]') == (5, 'Result too long - use ans', '[[0.5,1e-309]]')
    assert calc(c, '10^309*ans[0,1]') == (0, '1', '')
    assert calc(c, '[[1/2,10^(-309)]]', True) == (0, '[[.5,.1e-308]]', '')
    for huge in ('10^400', '10^(-400)', 'exp(1000)', 'exp(-1000)'):
        assert calc(c, '7') == (0, '7', '')
        assert calc(c, '[[1/2,'+huge+']]', True) == (4, 'DEC out of range - retry EXACT', '')
        assert calc(c, 'ans') == (0, '7', '')
    assert calc(c, '[[2^60,1/2]]')[2] == '[[1.15292150461e18,0.5]]'
    # opt34 packed both strings into the same card; all of these now fit.
    for n in (2, 3, 4, 5):
        x = matrix(n)
        k, p, alt = calc(c, x)
        assert k == 0 and p == x and alt == x.replace('1/3', '0.33333333')
    for n in (6, 7, 8):
        x = matrix(n, 4, 4)
        k, p, alt = calc(c, x)
        assert k == 0 and p == x and len(alt) == 185+n and len(p)+len(alt) > 254

    assert calc(c, 'Digits(6)')[1] == '6' and calc(c, 'scientific_format(1)')[1] == '1'
    assert calc(c, '[[1/7,1],[pi,1/3]]')[2] == '[[1.42857e-1,1],[3.14159e0,3.33333e-1]]'
    assert calc(c, '7*ans[0,0]') == (0, '1', '')


def keys(path, *, expanded=False):
    for natural in (False, True):
        t, h = replay(path, MAT+'F3 F3 UP F4 F3 F3', natural)
        assert h == snapshot(1, EM)
        assert t[-7].frame == t[-5].frame != t[-6].frame
        assert t[-3].frame == t[-1].frame != t[-2].frame
        frames.extend(x.frame for x in t)
    for dec in (False, True):
        prefix, changes, entry = (DEC, [1], AM) if dec else ('', [], EM)
        v = FatFs()
        r, m, _ = session(path, prefix+MAT+'F3 3 TIMES SH ENTER ENTER . .', v)
        assert r == [(X, dec), (b'3*ans', dec)] and m == changes
        assert v.files[H] == snapshot(1, entry + (b'A\t3*ans\t[[1,0.0],[6,1.5]]\n'
                                                   if dec else b'E\t3*ans\t[[1,0],[6,3/2]]\n'))
        v = FatFs()
        r, m, _ = session(path, prefix+MAT+'F3 UP F2 ENTER . .', v)
        assert r == [(X, dec), (X if dec else VIEW, dec)] and m == changes
        if dec:
            assert json.loads(v.files[CFG])['calc_approx']
    # F3 in the input-only page is inert. CopyE and CopyR retain their roles.
    for chord, text in [('UP F4 F3 F1', X), ('UP F4 F3 F3 F1', VIEW),
                        ('UP F4 F2 F2 F3 F1', X), ('SH LP SH RP', VIEW)]:
        r, m, _ = session(path, MAT+'F3 '+chord+' ENTER . .', FatFs())
        assert r == [(X, 0), (text, 0)] and not m, (chord, r, m)
    v = FatFs()
    r, m, _ = session(path, 'X SH 1 '+MAT+'X SH 1 X PLUS X ENTER . . F3 F3 X ENTER . .', v)
    assert r == [(b'x:='+X, 0), (b'x:=x+x', 0), (b'x', 0)] and not m
    assert v.files[H].endswith(b'E\tx\t[[2/3,0],[4,1]]\n')
    slots = snapshot(8, b'M1\t[[1,2],[3,4]]\nL1\t[7,9]\n')
    v = FatFs({H: snapshot(1, b'E\tinv(M1)\t0\n'), PRIMARY: slots})
    r, m, _ = session(path, 'UP F1 ENTER . . F3 UP F2 ENTER . .', v)
    assert r == [(b'inv(M1)', 0), (b'[[-2,1],[1.5,-0.5]]', 0)] and not m
    assert v.files[PRIMARY] == slots and v.writes == 1 and len(v.files) == 3
    # 191 bytes fit; 192/193 are entirely refused (the editor remains empty).
    for n in (6, 7, 8):
        x = matrix(n, 4, 4).encode()
        v = FatFs({H: snapshot(1, b'E\t'+x+b'\t1\n')})
        r, m, _ = session(path, 'UP F1 ENTER . . F3 UP F2 ENTER . .', v)
        expected = [(x, 0)]
        if n == 6:
            expected.append((x.replace(b'1/3', b'0.33333333'), 0))
        assert r == expected and not m, (n, r)
    # Force eviction, delete the latest, alternate short scalar/matrix cards.
    history,backup,n=('/history5.txt','/history5.bak',64) if expanded else (H,'/calc_history.bak',20)
    initial=snapshot(1,E3*n)
    v = FatFs({history:initial})
    r, m, _ = session(path, MAT+'F3 '+THIRD+'F3 '+MAT+'F3', v)
    assert r == [(X, 0), (b'1/3', 0), (X, 0)] and not m
    assert v.files[history]==initial and v.files[backup]==snapshot(2,E3*(n-3)+EM+E3+EM)
    for k, h in [(THIRD+MAT+'F3 UP F5 F3 F2 ENTER . .', E3+E3),
                 (MAT+'F3 '+THIRD+'F3 UP UP F3 F2 ENTER . .', EM+E3+EM)]:
        t, actual = replay(path, k, True)
        assert actual == snapshot(1, h)
        frames.extend(x.frame for x in t)
    v = FatFs()
    r, m, _ = session(path, MAT+'F3 1 SLASH ENTER . . F3 ON '+THIRD, v)
    assert r == [(X, 0), (b'1/', 0), (b'1/3', 0)] and not m
    assert EM+b'!\t1/\t' in v.files[H] and v.files[H].endswith(E3)
    v = FatFs()
    expr = DEC+MAT+'F3 SH PLUS SIN X SH DOWN SH DOWN 1 SH DOWN 1 0 0 0 0 ENTER '
    r, m, f = session(path, expr+'F3 ON F3 . . F3 ON '+THIRD, v, hold=3, skip=1)
    assert r == [(X, 1), (b'sum(sin(x),x,1,10000)', 1), (b'1/3', 1)] and m == [1]
    assert len(f) == 4 and f[0] == f[1] and v.files[H] == snapshot(1, AM+A3)


def compare(path, old=False):
    output = []
    for prefix, dec, entry in [('', 0, EM), (DEC, 1, AM)]:
        for toggle in ['', 'F3']:
            v = FatFs()
            r, m, _ = session(path, prefix+MAT+toggle, v)
            assert r == [(X, dec)] and m == ([1] if dec else [])
            assert v.files[H] == snapshot(1, entry)
            output.append((v.files, v.writes))
        assert output[-1] == output[-2]
        w = FatFs(v.files)
        assert session(path, 'UP F3 F6 F3', w) == ([], [], [])
        assert not w.writes and w.files == v.files
    # Confirm the previous firmware really ignored this key, not a UI illusion.
    r, _, _ = session(path, MAT+'F3 UP F2 ENTER . .', FatFs())
    assert r[-1] == (X if old else VIEW, 0)
    t, h = replay(path, MAT+'F3 '*10, True)
    assert h == snapshot(1, EM)
    return output, (sum(x.work for x in t[-13:-10]), sum(x.work for x in t[-10:]))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline')
    parser.add_argument('--expanded',action='store_true')
    parser.add_argument('elf')
    a = parser.parse_args()
    with redirect_stdout(io.StringIO()) as log:
        engine(a.elf)
        keys(a.elf,expanded=a.expanded)
        current, cost = compare(a.elf)
        frame_count = len(frames)
        stacks = re.findall(r'stack bytes touched UI/worker (\d+) (\d+)', log.getvalue())
        maximum = tuple(max(map(int, xs)) for xs in zip(*stacks))
        if a.baseline:
            old, before = compare(a.baseline, old=True)
            assert old == current
    print('ARM blocks (ENTER + 2 idle, 10 F3):', before if a.baseline else '-', '->', cost)
    print('PASS linked matrix previews, CopyR, Ans, M/L, mode, cancel, archive, limits;',
          frame_count, 'frames', hashlib.sha256(b''.join(frames[:frame_count])).hexdigest()[:16],
          'UI/worker stack', maximum)
