"""Check the certified integer card against the ordinary Giac display path.

Exact and DEC routes, scratch tokens, full Ans/history and the final user
cancellation point must keep their semantics. No production instrumentation.
"""
import argparse
from collections import Counter
import random
from unicorn import UC_HOOK_CODE
from cas_arithmetic import request, worker
from fd import H, FatFs, session, snapshot

PRINT = '_ZNK4giac3gen5printB5cxx11EPKNS_7contextE'
OUT = '_ZN4giac11history_outEPKNS_7contextE'


def track(path):
    pair = worker(path)
    c = pair[0]
    hits = Counter()
    def record(cpu, pc, size, tag):
        hits[tag] += 1
    for name in (PRINT, OUT):
        addr = c.sym[name] & ~1
        c.u.hook_add(UC_HOOK_CODE, record, name, begin=addr, end=addr)
    c.u.ctl_flush_tb()
    def observe(expr, dec=False, deg=False):
        hits.clear()
        return (*request(pair, expr, dec, deg), hits[PRINT], hits[OUT])
    return observe


def integers():
    yield from (('-0', 0), ('(-2147483647)', -2147483647), ('-(-2147483647)', 2147483647),
                ('0/5', 0), ('(1/2+1/3)*12', 10), ('2/3+1/3', 1),
                ('1+'*95+'1', 96), ('('*16+'1'+')'*16, 1))
    for i in range(10):
        for n in (10**i-1, 10**i, 10**i+1):
            for signed in (n,-n):
                yield str(signed), signed
    rng = random.Random(0xd339)
    for i in range(192):
        u, v = rng.randrange(1,40001), rng.randrange(1,40001)
        if i % 4 == 0:
            yield f'({u}-{v})*{v}', (u-v)*v
        elif i % 4 == 1:
            yield f'-{u}*{v}+{u}', -u*v+u
        elif i % 4 == 2:
            yield f'({u}*{v})/{u}', v
        else:
            yield f'({u}/{v})*{v}', u


def check(elf, baseline):
    new = track(elf)
    ref = track(baseline) if baseline else None
    count = 0
    for expr, want in integers():
        deg = bool(count & 1)
        r = new(expr, False, deg)
        if ref:
            old = ref(expr, False, deg)
            assert old[:3] == r[:3] and old[3:] == (1,1), (expr, old, r)
        assert r[0][:3] == (0, str(want), ''), (expr, want, r)
        assert r[1:] == (0,1,0,1), (expr,r)
        if count % 17 == 0:
            ans = new('ans')
            if ref: assert ans == ref('ans')
            assert ans[0][:3] == (0,str(want),'') and ans[1] > 0
        count += 1
    assert count == 260
    print('PASS', count, 'signed integer cards, exact Ans, one scratch token, one commit and no Giac print')

    def control(expr, dec=False, direct=False):
        now = new(expr, dec)
        if ref:
            before = ref(expr, dec)
            if direct:
                assert before[:3] == now[:3] and before[3:] == (1,1), (expr, before, now)
            else:
                assert before == now, (expr, before, now)
        if direct:
            assert now[1:] == (0,1,0,1), (expr, now)
        elif not now[0][0]:
            # A DEC scalar can use its own formatter. A fallback still
            # enters Giac's parser or its ordinary printer (or both).
            assert now[1] > 0 or now[3] > 0, (expr, now)
        return now[0]
    for digits in (1,2,8,12,13):
        control('Digits('+str(digits)+')')
        assert control('37+42',direct=True)[:3] == (0,'79','')
        control('37+42', True)
        control('23/20')
        control('ans')
    for expr in ('a:=293', 'a+2', 'a', 'ans', '3^5', '1/3', '22/7', '1/0',
                 'sqrt(4)', '[[5,2],[0,1]]', '2.0+4', '2147483647+1', '2(3+4)',
                 'autosimplify(0)', '37+42', 'autosimplify(1)',
                 'autosimplify(2)', '37+42', 'autosimplify(1)',
                 'integer_format(16)', '37+42', 'integer_format(10)',
                 'epsilon(0.001)', '37+42', 'epsilon(1e-12)',
                 'complex_mode(1)', '37+42', 'complex_mode(0)'):
        if expr == '[[5,2],[0,1]]':
            # E's separate bounded exact-array writer now takes this card.
            # Demand the same status, token, output and single commit,
            # while comparing to one original Giac print (now zero).
            assert control(expr, direct=True) == (0, expr, '', b'\x00\x07\x00\x00')
        else:
            control(expr)
    assert control('37+42',direct=True)[:3] == (0,'79','')
    assert control('a')[:2] == (0,'293')
    print('PASS digits, DEC, fraction, parse, matrix, binding and simplifier controls')


def cancel(elf):
    expr = b'(1/2+1/3)*12'
    seed = b'E\t'+expr+b'\t0\n'
    vol = FatFs({H:snapshot(1,seed)})
    keys = '4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
    req, changed, stopped = session(elf,keys,vol,hold=3,skip=1,pause_at=(OUT,1))
    assert req == [(b'43/47',0),(expr,0),(b'ans',0)] and not changed
    assert len(stopped)==4 and stopped[0]==stopped[1]
    lines = b'E\t43/47\t43/47\t0.914893617021\nE\tans\t43/47\t0.914893617021\n'
    assert vol.files['/calc_history.bak'] == snapshot(2,seed+lines)
    print('PASS ON at final integer commit preserves Ans and previous history')


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('elf')
    ap.add_argument('--baseline')
    args = ap.parse_args()
    check(args.elf, args.baseline)
    cancel(args.elf)
