#!/usr/bin/env python3
"""Bounded exact combinations and assignment safety on the linked ARM Calc worker."""
import argparse
from math import comb
from numeric import Calc, begin, take
from fd import FatFs, H, session, snapshot
from unicorn import UC_HOOK_BLOCK

LIMIT = 'Combination limit exceeded'
FACT = 'Factorial size limit (n <= 254)'


def evaluate(c, expr, dec=False):
    begin(c, expr, dec)
    c.worker()
    return take(c)


def answer(c, expr, expected, dec=False):
    r = evaluate(c, expr, dec)
    assert r[:2] == (0, str(expected)), (expr, r, expected)
    return r


def exact(c, expr, value):
    status, text, alt = evaluate(c, expr)
    if status == 0:
        assert text == str(value), (expr, text, value)
        return 0
    assert status == 5 and text == 'Result too long - use ans', (expr, status, text)
    # Reconstruct the complete integer from stored Ans, not from a float or
    # a decimal prefix. The top chunk does not discard any extra high bits.
    assert evaluate(c, 'q:=ans')[0] == 5
    answer(c, 'sign(q)', 1 if value > 0 else -1)
    a = abs(value)
    for start in range(0, a.bit_length(), 420):
        part = f'iquo(abs(q),2^{start})' if start else 'abs(q)'
        limb = a >> start
        if start+420 < a.bit_length():
            part = f'irem({part},2^420)'
            limb &= (1 << 420)-1
        answer(c, part, limb)
    return 1


def panel(path):
    c = Calc(path)
    cases = [
        ('binomial(12,4)', 495), ('comb(500,498)', 124750),
        ('binomial(600,300)', comb(600,300)), ('comb(1000,500)', comb(1000,500)),
        ('binomial(1693,846)', comb(1693,846)),
        ('binomial(1000000000,999999999)', 1000000000),
        ('comb(1000000000,1000000000)', 1), ('binomial(255,256)', 0),
        ('binomial(-3,2)', 6), ('comb(-3,3)', -10), ('binomial(-3,3)', -10),
        ('comb(-3,1000000000)', comb(1000000002,2)),
        ('binomial(-1,2147483647)', -1), ('comb(0,0)', 1), ('binomial(3,-1)', 0),
        ('binomial(2147483647,3)', comb(2147483647,3)),
        ('binomial(-2147483648,2)', comb(2147483649,2)),
        ('comb(4294967295,2)', comb(4294967295,2)),
        ('binomial(4294967296,2)', comb(4294967296,2)),
        ('binomial(2^80,2^80-2)', comb(2**80,2)),
        ('binomial(-2^80,3)', -comb(2**80+2,3)),
        ('comb(-3,2^80+1)', -comb(2**80+3,2)),
        ('comb(-1,2^80+1)', -1), ('comb(2^80,2^80)', 1), ('binomial(20,2^100)', 0),
        ('comb(2^1688-1,1)', 2**1688-1), ('comb(2^1688,0)', 1),
    ]
    large = sum(exact(c,e,n) for e,n in cases)
    for expr, expected in [('binomial(600,300)', '1.35107941996e179'),
                           ('comb(-3,2)', '6'), ('binomial(600,300,1/2)', '0.032559931335')]:
        answer(c,expr,expected,True)
    answer(c, 'binomial(3,1,1/2)', '3/8')
    answer(c, 'binomial(9,4,0.5)', '0.24609375')
    answer(c, 'binomial(10,2/3)', 'binomial(10,2/3)')
    answer(c, 'binomial(z,2)', '1/2*z!/((z-2)!)')
    answer(c, 'binomial(10.0,3)', 120)
    assert evaluate(c, 'binomial(5/2,2)')[2] == '1.875'
    print('PASS',len(cases),'exact values incl',large,'reconstructed from Ans; DEC, probabilities and nonintegers')


def stores(path):
    c = Calc(path)
    for dec in [False,True]:
        for target, rhs, error in [
                ('q','binomial(1694,847)',LIMIT), ('q','comb(2^1688,1)',LIMIT),
                ('q','comb(1700,850)',LIMIT), ('q','binomial(5000,2500)%97',LIMIT),
                ('q','[1,binomial(5000,2500)]',LIMIT), ('q','[[1,2],[comb(5000,2500),0]]',LIMIT),
                ('q','comb(1000000000,500000000)',LIMIT), ('q','[2,300!]',FACT),
                ('q[0]','comb(5000,2500)',LIMIT), ('q[1]','[3,300!]',FACT),
                ('[q,r]','[3,comb(5000,2500)]',LIMIT), ('q','300!',FACT)]:
            initial = '[19,23]' if target.startswith('q[') else '19'
            answer(c,'q:='+initial,initial,dec)
            answer(c,'r:=29','29',dec)
            seed = answer(c,'43/47','43/47')
            expr = target+':='+rhs
            assert evaluate(c,expr,dec) == (4, error, ''), expr
            assert evaluate(c,'ans') == seed
            answer(c,'q',initial)
            answer(c,'r','29')
        answer(c, 'q:=comb(10,4)',210,dec)
        answer(c, 'q+1',211)
    print('PASS scalar, indexed, grouped and multiple rejected assignments retain variables and Ans; recovery')


def cancel(path):
    c = Calc(path)
    name = next(k for k in c.sym if 'hp39_comb_block' in k and not k.startswith('__'))
    seed = b'E\tbinomial(600,300)\t0\n'
    v = FatFs({H: snapshot(1,seed)})
    keys = '4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
    requests, changes, paused = session(path, keys, v, hold=3, skip=1, pause_at=(name,27))
    assert requests == [(b'43/47',0),(b'binomial(600,300)',0),(b'ans',0)] and not changes
    assert len(paused)==4 and paused[0]==paused[1]
    lines = b'E\t43/47\t43/47\t0.914893617021\nE\tans\t43/47\t0.914893617021\n'
    assert v.files['/calc_history.bak']==snapshot(2,seed+lines)
    print('PASS UI pause inside block 27, F3 ignored, ON retained 43/47 and history')


def measure(path):
    c=Calc(path)
    blocks=0
    def count(u,pc,size,extra):
        nonlocal blocks
        blocks+=1
    c.u.hook_add(UC_HOOK_BLOCK, count)
    c.u.ctl_flush_tb()
    answer(c,'binomial(500,498)',124750)
    return blocks


if __name__ == '__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--baseline')
    a=p.parse_args()
    panel(a.elf)
    stores(a.elf)
    cancel(a.elf)
    if a.baseline:
        print('PASS translated blocks (not wall time) C(500,498)',measure(a.baseline),'->',measure(a.elf))
