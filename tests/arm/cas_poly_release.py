"""Linked Calc worker: bounded definite polynomials and polynomial sequences."""
import argparse
from fractions import Fraction
from math import isclose
from pathlib import Path
from cas_abort_store import observe, DATA
from numeric import Calc, answer, begin, take

AREAS=[
 ('int(3*x^2+2*x-4,x,1,3)', 26),
 ('int((2*x-3)^6,x,-1,1)', Fraction(39062,7)),
 ('int(x^2,x,4,-1)', Fraction(-65,3)),
 ('int((t+2)*(t-1),t,-2,3)', Fraction(25,6)),
 ('int(3*x^6-4*x^2+7,x,-64,64)', Fraction(6*64**7,7)-Fraction(8*64**3,3)+896),
 ('int(x^3,x,-4,4)',0),
 ('int(x^2,x,0,0)',0),
 ('int(x^2,x,0,4/3)',Fraction(64,81)),
 ('int(x^2,x,63,65)',Fraction(24578,3)),
]
SEQS=[
 ('seq(x^2+x,x,1,8)', [k*k+k for k in range(1,9)]),
 ('seq(t^2,t,7,-5,3)',[49,16,1,4,25]),
 ('seq((x+1)^3,x,-3,4,-2)',[-8,0,8,64]),
 ('seq(x^2,x,2,2)',[4]),
 ('seq(x^2,x,63,65)',[3969,4096,4225]),
 ('seq(x^2,x,1,4,1/2)',[1,Fraction(9,4),4,Fraction(25,4),9,Fraction(49,4),16]),
]
EXTRAS=['int(1/x,x,-1,1)','int(cos(x),x,-1,1)','seq(sin(x),x,-3,3)',
        'int(exp(x^2),x,0,1)','seq(x+y,x,1,4)','seq(x^2,x,0,1,0)']

def one(c,expr,dec=False,deg=False):
    begin(c,expr,dec,deg)
    c.worker()
    return take(c)

def gate(elf,base=None):
    c=Calc(elf)
    for expr,y in AREAS:
        got=answer(c,expr)
        assert Fraction(got)==y,(expr,got,y)
        assert Fraction(answer(c,'ans'))==y
        assert isclose(float(answer(c,expr,True)),float(y),rel_tol=1e-9,abs_tol=1e-10)
    for expr, values in SEQS:
        got=answer(c,expr)
        expected='['+','.join(map(str,values))+']'
        assert got==expected,(expr,got,expected)
    assert answer(c,'x:=11')=='11'
    assert answer(c,'int(x^2,x,0,3)')=='9'
    assert answer(c,'seq(x^2,x,-2,2)')=='[4,1,0,1,4]'
    assert answer(c,'x')=='11'
    del c
    if base:
        c,old=Calc(elf),Calc(base)
        for e in [s for s,_ in AREAS+SEQS]+EXTRAS:
            for dec,deg in ((False,False),(True,False),(False,True),(True,True)):
                a,b=one(c,e,dec,deg),one(old,e,dec,deg)
                assert a==b,(e,dec,deg,a,b)
        del c,old
    c=Calc(elf)
    symbol=next(k for k in c.sym if 'hpPolynomialArea' in k and not k.startswith('__'))
    del c
    state,saved=observe(elf,'q:=int(x^2,x,0,3)',symbol,1,False)
    # Integrate itself already stores the assumption record before entering
    # either numerical path. Keep that old side effect and no new writes.
    baseline_archive=DATA.replace(b'\nb\t',b'\nassumptions\t[]\nb\t')
    assert state[0]=='19' and saved==baseline_archive,(state,saved,baseline_archive)
    print('PASS',len(AREAS), 'integrals',len(SEQS), 'sequences, EXACT/DEC/RAD/DEG and ON/Ans/reopen',flush=True)

if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('elf',type=Path)
    p.add_argument('baseline',type=Path,nargs='?')
    a=p.parse_args()
    gate(a.elf,a.baseline)
