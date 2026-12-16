#!/usr/bin/env python3
"""Exact-angle, pole and unit checks in the real ARM worker and Calc key path."""
import argparse
import math
from numeric import Calc, begin, take
from fd import FatFs,H,session,snapshot

def run(c, expr, deg=False, dec=False):
    begin(c, expr, dec, deg)
    c.worker()
    return take(c)

def exact(c,e,want,g=False):
    r=run(c,e,g)
    assert r[:2]==(0,want),(e,g,want,r)
    return r

def near(c,e,want,g):
    r=run(c,e,g)
    assert r[0]==0 and math.isclose(float(r[1]),want,rel_tol=6e-12,abs_tol=1e-11),(e,g,want,r)

def roots(path):
    c=Calc(path)
    for deg in (False,True):
        for arg,rad,n in [('2-sqrt(3)','1/12*pi',15), ('1/(2+sqrt(3))','1/12*pi',15),
                          ('sqrt(3)/3','1/6*pi',30), ('1/sqrt(3)','1/6*pi',30),
                          ('1','1/4*pi',45), ('sqrt(3)','1/3*pi',60),
                          ('2+sqrt(3)','5/12*pi',75), ('1/(2-sqrt(3))','5/12*pi',75)]:
            for sign in ('','-'):
                exact(c,'atan('+sign+'('+arg+'))',sign+(str(n) if deg else rad),deg)
        for arg,v in [('267949192/1000000000',.267949192),('577350269/1000000000',.577350269),
                      ('999999999/1000000000',.999999999),('2-sqrt(3)+1/10^12',2-math.sqrt(3)+1e-12)]:
            for sign in (1,-1):
                e='atan('+('' if sign==1 else '-')+'('+arg+'))'
                r=run(c,e,deg)
                assert r[0]==0 and 'atan(' in r[1],(deg,e,r)
                near(c,'evalf(ans)',sign*math.atan(v)*(180/math.pi if deg else 1),deg)
    print('PASS 32 true special angles and 16 exact near misses, both signs and units')

def ratios(path):
    c=Calc(path)
    for deg in (False,True):
        factor=180/math.pi if deg else 1
        for e,pole in [('atan((1+x)/(1-x))',1),('atan((x-1)/(1+x))',-1)]:
            r=run(c,e,deg)
            assert r[0]==0 and 'floor' not in r[1],(deg,e,r)
            bad=run(c,'subst(ans,x,'+str(pole)+')',deg)
            assert bad[:2]==(4,'undef'),(e,bad)
            assert run(c,'ans',deg)==r,(e,r)
            exact(c,'subst(ans,x,0)',('-' if pole<0 else '')+('45' if deg else '1/4*pi'),deg)
            for x in (2,-2,0):
                assert run(c,e,deg)==r
                near(c,'evalf(subst(ans,x,'+str(x)+'))',factor*math.atan((x+pole)/(1-pole*x)),deg)
        e='atan((1+sin(x))/(1-sin(x)))'
        assert run(c,e,deg)[0]==0
        assert run(c,'subst(ans,x,'+('90' if deg else 'pi/2')+')',deg)[:2]==(4,'undef')
        assert run(c,'atan((1+sqrt(2))/(1-sqrt(2)))',deg)[0]==0
        near(c,'evalf(ans)',factor*math.atan((1+math.sqrt(2))/(1-math.sqrt(2))),deg)
    print('PASS direct and nested poles, both sides, ANGLE conversion and saved Ans')

def controls(path,old):
    a,b=Calc(old),Calc(path)
    count=0
    for deg in (False,True):
        for dec in (False,True):
            for e in ['atan(x)','atan(-x)','atan(1/x)','atan(x^3-x+2)','atan(3*x+4)',
                      'atan(1/2*x-1)','atan(1/2)','atan(-3/2)','atan(-2)','atan(0.5)',
                      'atan(0)','atan(sin(x))','atan(tan(x))','atan(sqrt(x))',
                      'atan((1+x^2)/(1-x^2))','atan([0,1/2,1])','atan([x,1/x])',
                      'atan(+infinity)','atan(-infinity)','atan(undef)',
                      'diff(atan(x),x)','int(1/(x^2+4),x)','ans']:
                x,y=run(a,e,deg,dec),run(b,e,deg,dec)
                assert x==y,(e,deg,dec,x,y)
                count+=1
    for setup in ('complex_mode(1)','complex_variables(1)','assume(x>0)','x:=3/5',
                  'autosimplify(0)','autosimplify(2)'):
        a,b=Calc(old),Calc(path)
        for e in (setup,'atan(x)','atan(1/x)','atan(2*x+1)','ans','x','assumptions'):
            x,y=run(a,e),run(b,e)
            assert x==y,(setup,e,x,y)
            count+=1
    print('PASS',count,'unchanged exact/decimal, scalar, vector, symbolic, mode and binding controls')

def cancellation(path):
    expr=b'atan((1+x)/(1-x))'
    seed=b'E\t'+expr+b'\t0\n'
    v=FatFs({H:snapshot(1,seed)})
    keys='4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
    tag='_ZN4giac4atanERKNS_3genEPKNS_7contextE'
    requests,changes,paused=session(path,keys,v,hold=3,skip=1,pause_at=(tag,1))
    assert requests==[(b'43/47',0),(expr,0),(b'ans',0)] and not changes,(requests,changes)
    assert len(paused)==4 and paused[0]==paused[1]
    lines=b'E\t43/47\t43/47\t0.914893617021\nE\tans\t43/47\t0.914893617021\n'
    assert v.files['/calc_history.bak']==snapshot(2,seed+lines)
    print('PASS ON during atan keeps history and prior Ans')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--baseline')
    opts=p.parse_args()
    roots(opts.elf)
    ratios(opts.elf)
    cancellation(opts.elf)
    if opts.baseline:controls(opts.elf,opts.baseline)
