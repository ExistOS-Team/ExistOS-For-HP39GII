#!/usr/bin/env python3
"""ARM Calc regression: real positive beta tails, densities and inverse CDFs.

Non-elementary constants were independently bracketed with a positive-term
Euler series normalized by 288/384-bit MPFR complete beta. No production CF or
inverse routine is used as a reference. Only the stdlib + ARM harness needed.
"""
import argparse, math
from numeric import Calc,begin,take
from fd import session,FatFs,H,snapshot
def run(c,e,d=False,g=False):
    begin(c,e,d,g);c.worker();return take(c)
def check(c,e,x,d,g):
    r=run(c,e,d,g)
    if x=='oo':assert r[:2]==(0,'oo'),(e,r);return
    assert not r[0] and math.isclose(float(r[1]),x,rel_tol=8e-12,abs_tol=0.),(e,r,x,d,g)
def cases():
    # Float marks keep these numeric in EXACT as well as DEC.
    yield 'betad_icdf(700,700,0.25)', .490985874543521008
    yield 'betad_icdf(600,800,0.75)', .437474466067794273
    yield 'betad_icdf(700,700,0.25,0.75)', 1-2*.490985874543521008
    yield 'betad_icdf(700,700,0.5)', .5
    yield 'betad_icdf(0.5,0.5,0.25)', (2-math.sqrt(2))/4
    yield 'betad_icdf(0.5,0.5,0.75)', (2+math.sqrt(2))/4
    yield 'betad_icdf(2,0.25,0.125)', .689787281751426196
    yield 'betad_icdf(0.03125,1000000,0.75)', 5.78494542338661675e-11
    yield 'betad_icdf(0.5,1000000,0.9375)', 1.73488393376244682e-6
    yield 'betad_icdf(0.0078125,256,0.0625)', 1.64946393644982444e-157
    yield 'betad_icdf(1000000,1000000,0.25)', .499761531846
    yield 'betad_icdf(700,700,1e-15)', .395045005546999458
    yield 'betad_icdf(700,700,1/2^50)', .394855175995
    yield 'betad_icdf(700,700,0)', 0.
    yield 'betad_icdf(700,700,1)', 1.
    yield 'betad_icdf(0.001,0.001,0.5)', .5
    yield 'betad_icdf(2000000,1,0.5)', .5**(1/2000000)
    yield 'betad_cdf(1.,1./2^38,0.875)', -math.expm1(math.log(.125)*2**-38)
    yield 'betad_cdf(1.,2.,0.125,0.875)', .75
    yield 'betad_cdf(0.5,0.5,0.25)', 1/3
    yield 'betad_cdf(600,800,0.4375)', .750611018354438668
    yield 'betad_cdf(0.03125,1000000,1.0/2^40)', .658722755103234934
    yield 'betad(0.03125,1000000,1.0/2^40)', 22633521561.1283081
    yield 'betad(700,700,0.5)', 29.8487759931587897
    yield 'betad(600,800,0.4375)', 23.9140065148356092
    yield 'betad(700,700,0.)', 0.
    yield 'betad(700,700,1.)', 0.
    yield 'betad(1.,700,0.)', 700.
    yield 'betad(700,1.,1.)', 700.
    yield 'betad(0.5,0.5,0.)', 'oo'
    yield 'betad(0.5,0.5,1.)', 'oo'
    yield 'binomial_cdf(1000,0.5,500)', .5+math.comb(1000,500)/2**1001
def positive(path):
    n=0
    for d,g in [(True,True),(False,False)]:
        c=Calc(path)
        for e,v in cases():
            check(c,e,v,d,g); n+=1
    for e,v in [('betad_cdf(700,700,1/2)',.5),('betad(700,700,1/2)',29.8487759931587897),
                ('betad_cdf(600,800,7/16)',.750611018354438668),('betad(600,800,7/16)',23.9140065148356092)]:
        check(c,e,v,True,False); n+=1
    print('PASS',n,'distribution values, analytic boundaries and binomial CDF',flush=True)
def refusal(path):
    tests=[('q','betad_icdf(0.001,2,0.25)'),
           ('q[0]','betad_icdf(1000001,10000,0.25)'),
           ('[q,r]','[11,betad_icdf(0.01,1,1e-6)]'),
           ('q','betad_icdf(1,0.125,0.999)')]
    for d in (False,True):
        c=Calc(path)
        for target,rhs in tests:
            init='[19,23]'if target=='q[0]'else'19'
            assert run(c,'q:='+init)[:2]==(0,init)
            assert run(c,'r:=29')[:2]==(0,'29')
            old=run(c,'43/47')
            r=run(c,target+':='+rhs,d,d)
            assert r==(4,'Gamma/Beta/Psi range',''),(target,rhs,r)
            assert run(c,'ans')==old
            assert run(c,'q')[:2]==(0,init)
            assert run(c,'r')[:2]==(0,'29')
            check(c,'betad_icdf(600,800,.75)',.437474466067794273,d,d)
    print('PASS',2*len(tests),'rejections preserve q/r/Ans and permit retry',flush=True)
def cancel(path):
    c=Calc(path)
    where=next(s for s in c.sym if 'hp39betaL7pairCdf' in s)
    e=b'betad_icdf(600,800,0.75)'
    seed=b'E\t'+e+b'\t0\n'
    v=FatFs({H:snapshot(1,seed)})
    keys='4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
    req,ch,pause=session(path,keys,v,hold=3,skip=1,pause_at=(where,2))
    assert req==[(b'43/47',0),(e,0),(b'ans',0)]and not ch,(req,ch)
    assert len(pause)==4 and pause[0]==pause[1]
    lines=b'E\t43/47\t43/47\t0.914893617021\nE\tans\t43/47\t0.914893617021\n'
    assert v.files['/calc_history.bak']==snapshot(2,seed+lines)
    print('PASS ON during inverse iteration; F3 paused, Ans/history preserved',flush=True)
if __name__=='__main__':
    ap=argparse.ArgumentParser();ap.add_argument('elf');ap.add_argument('groups',nargs='*')
    a=ap.parse_args()
    for name in a.groups or ['cancel','refusal','positive']:globals()[name](a.elf)
