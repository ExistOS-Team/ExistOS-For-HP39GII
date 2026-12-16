"""Linked Calc matrix preview: independent rational references and real key paths."""
import argparse
import ast
import hashlib
import io
import math
import re
from contextlib import redirect_stdout
from fractions import Fraction
from editor import replay
from fatfs import FatFs, snapshot
from fd import H, KEYS, frames, session

KEYS.update(COMMA=48)
from numeric import Calc, ENGINE, RESULT, begin
from unicorn import UC_HOOK_BLOCK


def square(n, cell):
    return '['+','.join('['+','.join(str(cell(i,j)) for j in range(n))+']' for i in range(n))+']'


def samples():
    for n in range(2, 7):
        for name, formula in (
                ('thirds', square(n, lambda i,j: '1/3')),
                ('sequence', square(n, lambda i,j: 1+i*n+j)+'/7'),
                ('tri', 'inv('+square(n, lambda i,j: 2 if i==j else int(abs(i-j)==1))+')'),
                ('dense', 'inv('+square(n, lambda i,j: 9 if i==j else (i*7+j*11+i*j)%6)+')')):
            yield (name, n), formula


def reference(key, expr):
    name, n = key
    if name == 'thirds':
        return [[Fraction(1, 3)]*n for _ in range(n)]
    if name == 'sequence':
        return [[Fraction(x, 7) for x in row] for row in ast.literal_eval(expr[:-2])]
    # Independent Gauss-Jordan on exact rationals, not another Giac print.
    a = [[Fraction(x) for x in row]+[Fraction(i == j) for j in range(n)]
         for i, row in enumerate(ast.literal_eval(expr[4:-1]))]
    for i in range(n):
        k = next(k for k in range(i,n) if a[k][i])
        a[k], a[i] = a[i], a[k]
        a[i] = [x/a[i][i] for x in a[i]]
        for j in range(n):
            if j != i:
                a[j] = [x-a[j][i]*y for x,y in zip(a[j],a[i])]
    return [row[n:] for row in a]


def result(c, expr, old=False, dec=False):
    begin(c, expr, dec)
    c.worker()
    assert c.call(c.sym['_ZN10CalcEngine14takeEvalResultEP14CalcEvalResult'], ENGINE, RESULT)
    d = bytes(c.u.mem_read(RESULT, 332 if old else 524))
    p, _, tail = d[1:257].partition(b'\0')
    active = d[329 if old else 521] == 1
    alt = tail if old else d[257:513]
    return d[0], p.decode(), alt.split(b'\0')[0].decode() if active else '', 0 if old else d[522]


def stats(path, old=False):
    c = Calc(path)
    cost = 0

    def block(*unused):
        nonlocal cost
        cost += 1

    c.u.hook_add(UC_HOOK_BLOCK, block)
    c.u.ctl_flush_tb()
    rows = {}
    for key, expr in samples():
        before = cost
        r = result(c, expr, old)
        rows[key] = r+(cost-before,)
        if old:
            continue
        code, primary, view, digits = r
        assert code == (5 if key == ('dense', 6) else 0) and primary
        assert 0 < len(view) <= 255 and 2 <= digits <= 12
        a, b = ast.literal_eval(view), reference(key, expr)
        assert len(a) == len(b)
        for row, want in zip(a, b):
            assert len(row) == len(want)
            for x, y in zip(row, want):
                if not y:
                    assert x == 0
                else:
                    ulp = 10.0**(math.floor(math.log10(abs(y)))+1-digits)
                    assert x*y > 0 and abs(x-float(y)) <= 0.500001*ulp, (key,digits,x,y)
    return rows


def preview_edges(path):
    c = Calc(path)
    # Two significant digits still cannot fit a full eighth-order recurring
    # matrix. Never quietly clip the final item or return a partial row.
    m = square(8, lambda i,j: 1)
    assert not result(c, m+'/3')[2]
    half = result(c, m+'/2')
    assert len(ast.literal_eval(half[2])) == 8 and half[2].count('.5') == 64
    assert result(c, '2*ans[7,7]')[:2] == (0,'1')
    # A ragged vector tree is valid. A ragged tagged matrix is not.
    assert result(c, '[[1/2],[1,2]]')[:3] == (0, '[[1/2],[1,2]]', '[[0.5],[1,2]]')
    for e in ['[[1/2,i]]','[[x,1/3]]','matrix[[1/2],[1,2]]','[[1/2],[0],[0],[0],[0],[0],[0],[0],[0]]']:
        assert not result(c,e)[2]
    assert result(c, '[[1/3,1e-200,-1e-309]]')[2].endswith('1e-200,-1e-309]]')
    assert not result(c, '[[1/3,0.75]]', dec=True)[2]
    exact = '[[1/2,10^(-309)]]'
    assert result(c, exact)[:3] == (5, 'Result too long - use ans', '[[0.5,1e-309]]')
    assert result(c, '10^309*ans[0,1]')[:2] == (0, '1')
    for e in ('[[1/2,10^400]]', '[[1/2,10^(-400)]]'):
        assert not result(c,e)[2]
        assert result(c,e,dec=True)[0] == 4


def ui(path, rows, old=False):
    disk = []
    for key in [('thirds',5),('dense',5),('dense',6)]:
        expr = dict(samples())[key].encode()
        prior = b'E\t'+expr+b'\t0\n'
        code, output, view, _, _ = rows[key]
        expected = prior + (b'!' if code else b'E') + b'\t'+expr+b'\t'+output.encode()+b'\n'
        v = FatFs({H:snapshot(1, prior)})
        r, m, _ = session(path,'UP F1 ENTER . . F3 F3 F3',v)
        assert r == [(expr,0)] and not m
        assert v.files['/calc_history.bak'] == snapshot(2,expected)
        assert v.writes == 1
        disk.append(v.files)
        if old:
            continue
        assert view
        w = FatFs(v.files)
        assert session(path,'UP F3 F6 F3',w) == ([],[],[]) and not w.writes and w.files == v.files
        # Keep the existing long-output error entry and original draft.
        # Reopen the most recent result, not an older stored expression.
        t, h = replay(path,'UP F1 ENTER . . F3 UP F4 F2 SH RIGHT SH DOWN F3 F3 SH LEFT SH UP',
                      True, saved=prior)
        assert h == snapshot(2,expected)
        assert t[-11].frame != t[-6].frame and t[-11].frame == t[-5].frame == t[-1].frame, key
        frames.extend(z.frame for z in t)
        if key == ('thirds',5):
            w = FatFs({H:snapshot(1,prior)})
            r, m, _ = session(path,'UP F1 ENTER . . F3 UP F2 ENTER . .',w)
            assert r == [(expr,0),(view.encode(),0)] and not m
        else:
            # 223- and 248-byte previews may be read, never inserted in part.
            w = FatFs({H:snapshot(1,prior)})
            r, m, _ = session(path,'UP F1 ENTER . . F3 UP F2 F6 ON 7 ENTER . .',w)
            assert r == [(expr,0),(b'7',0)] and not m
            w = FatFs({H:snapshot(1,prior)})
            r, m, _ = session(path, 'UP F1 ENTER . . F3 ON SH ENTER SH 5 0 COMMA 0 SH 6 ENTER . .', w)
            assert r == [(expr,0), (b'ans[0,0]',0)] and not m
            exact = str(reference(key,expr.decode())[0][0]).encode()
            assert b'E\tans[0,0]\t'+exact+b'\t' in w.files['/calc_history.bak']
    return disk


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline')
    parser.add_argument('elf')
    a = parser.parse_args()
    fresh = stats(a.elf)
    preview_edges(a.elf)
    with redirect_stdout(io.StringIO()) as log:
        d = ui(a.elf, fresh)
        count = len(frames)
        stacks = re.findall(r'stack bytes touched UI/worker (\d+) (\d+)', log.getvalue())
        maximum = tuple(max(map(int,x)) for x in zip(*stacks))
        if a.baseline:
            before = stats(a.baseline, True)
            assert sum(bool(x[2]) for x in before.values()) == 9
            assert all(before[k][:2]==fresh[k][:2] for k in before)
            assert ui(a.baseline,before,True) == d
    if a.baseline:
        for label, items in [('total', list(fresh)), ('previously available', [k for k in fresh if before[k][2]]),
                             ('5x5', [k for k in fresh if k[1]==5])]:
            print(label, 'ARM blocks', sum(before[k][-1] for k in items),'->',sum(fresh[k][-1] for k in items))
    print('PASS 20 matrix views, exact reference, wide inverse, long Ans, no partial copy;',
          count, 'frames', hashlib.sha256(b''.join(frames[:count])).hexdigest()[:16],
          'UI/worker stack', maximum)
