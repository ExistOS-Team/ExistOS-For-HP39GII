#!/usr/bin/env python3
"""ARM regressions: inverse-root sign, compact primitive, modes, aliases, and ON."""
import argparse
from unicorn import UC_HOOK_CODE
from numeric import Calc,begin,take
from fd import FatFs,H,session,snapshot

def run(c,e,d=False,g=False):
    begin(c,e,d,g)
    c.worker()
    return take(c)

def expect(c,e,want,d=False,g=False):
    result=run(c,e,d,g)
    assert result[:2]==(0,want),(e,result,want)
    return result

def hit(c, name='hpCertifiedPrimitive'):
    tag=next(s for s in c.sym if name in s and 'veneer' not in s and not s.startswith('__'))
    a=c.sym[tag]&~1
    calls=[]
    c.u.hook_add(UC_HOOK_CODE,lambda *unused:calls.append(1),begin=a,end=a)
    c.u.ctl_flush_tb()
    return tag,calls

def compact(path):
    c=Calc(path)
    tag,calls=hit(c)
    panel=[
        ('int(1/sqrt(1-x^2),x)','asin(x)'),
        ('int((1-x^2)^(-1/2),x)','asin(x)'),
        ('integrate(1/sqrt(1-x^2),x)','asin(x)'),
        ('int(1/sqrt(1-t^2),t)','asin(t)'),
        ('int(1/sqrt((1-x)*(1+x)),x)','asin(x)'),
        ('int(1/sqrt(9-4*x^2),x)','1/2*asin(2/3*x)'),
        ('int(1/sqrt(4-(2*x-1)^2),x)','1/2*asin(1/2*(2*x-1))'),
        ('int(1/sqrt(64-(6*x-3)^2),x)','1/6*asin(1/8*(6*x-3))'),
        ('int(1/sqrt(x-x^2),x)','asin(2*x-1)'),
        ('int(1/(1+x^2),x)','atan(x)'),
        ('int(1/(x^2+4),x)','1/2*atan(1/2*x)'),
        ('int(1/(9+4*x^2),x)','1/6*atan(2/3*x)'),
        ('int(1/(64+(6*x-3)^2),x)','1/48*atan(1/8*(6*x-3))'),
        ('int(-1/sqrt(1-x^2),x)','-asin(x)'),
        ('int(32767/(1+x^2),x)','32767*atan(x)'),
    ]
    for j,(e,want) in enumerate(panel):
        r=expect(c,e,want)
        assert run(c,'ans')==r and len(calls)==j+1,(j,e,r,calls)
    print('PASS',len(panel),'compact calls; exact printed form and Ans')
    return tag

def slopes(path):
    c=Calc(path)
    slopes=[
        ('1-x^2','3/5','5/4'),('1+x^2','3/4','4/5'),
        ('9-4*x^2','9/10','5/12'),('5+4*x-x^2','19/5','5/12'),
        ('x^2-1','5/4','4/3'),('1-(x-2)^2','13/5','5/4')]
    for q,t,y in slopes:
        out=run(c,'int(('+q+')^(-1/2),x)')
        assert out[0]==0,out
        expect(c,'normal(subst(diff(ans,x),x,'+t+'))',y)
    print('PASS six negative-half-power derivatives at exact rational interior points')

def mode(path):
    c=Calc(path)
    tag,calls=hit(c)
    e='int((1-x^2)^(-1/2),x)'
    for d,g,want in [(False,True,'1/180*pi*asin(x)'),(True,False,'asin(x)')]:
        expect(c,e,want,d,g)
    for bounds,y in [('0,1','1/2*pi'),('-1,1','pi'),('0,1/2','1/6*pi'),('1/2,0','-1/6*pi')]:
        expect(c,e[:-1]+','+bounds+')',y)
    expect(c,'int(32768/(1+x^2),x)','32768*atan(x)')
    expect(c,'int(1/sqrt(1-xx^2),xx)','asin(xx)')
    for setup in ('autosimplify(0)','autosimplify(2)'):
        expect(c,setup,'1')
        expect(c,e,'asin(x)')
    expect(c,'autosimplify(1)','1')
    expect(c,'x:=3/5','3/5')
    expect(c,e,'5/4*x')
    expect(c,'x','3/5')
    assert not calls,calls
    c=Calc(path)
    tag,calls=hit(c)
    expect(c,'assumptions:=[11,12]','[11,12]')
    expect(c,e,'asin(x)')
    expect(c,'assumptions','[]')
    assert len(calls)==1,calls
    expect(c,'assume(x>0)','x')
    expect(c,e,'asin(x)')
    assert len(calls)==1,calls
    print('PASS DEG/DEC, finite endpoints, reversed bounds, limits, setup and assumption side effects')

def anchors(path):
    c=Calc(path)
    for trig,exact,y in [('sin','(-sqrt(2)+sqrt(6))/4','1/12*pi'),
                         ('cos','(sqrt(2)+sqrt(6))/4','5/12*pi')]:
        for e in (trig+'(pi/12)','normal('+trig+'(pi/12))',exact):
            expect(c,'asin('+e+')',y)
            expect(c,'asin(-('+e+'))','-'+y)
        expect(c,'asin('+exact+')','15' if trig=='sin' else '75',False,True)
    expect(c,'asin(1/2)','1/6*pi')
    print('PASS exact inverse trigonometric anchors in normal, sine table and negative forms')

def cancel(path, tag, expr=b'int(1/sqrt(1-x^2),x)'):
    seed=b'E\t'+expr+b'\t0\n'
    v=FatFs({H:snapshot(1,seed)})
    keys='4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
    requests,changes,paused=session(path,keys,v,hold=3,skip=1,pause_at=(tag,1))
    assert requests==[(b'43/47',0),(expr,0),(b'ans',0)] and not changes,(requests,changes)
    assert len(paused)==4 and paused[0]==paused[1]
    lines=b'E\t43/47\t43/47\t0.914893617021\nE\tans\t43/47\t0.914893617021\n'
    assert v.files['/calc_history.bak']==snapshot(2,seed+lines)
    print('PASS', expr, 'paused after proof: F3 ignored, ON retained 43/47 and history')

def unit_slopes(path):
    c = Calc(path)
    for body, expression, point, slope in [
        ('(1-x^2)^(-1/2)', '1/180*pi*asin(x)', '3/5', '5/4'),
        ('1/sqrt(4-(2*x-1)^2)', '1/360*pi*asin(1/2*(2*x-1))', '11/10', '5/8'),
        ('1/(x^2+4)', '1/360*pi*atan(1/2*x)', '1', '1/5')]:
        expect(c, 'int(' + body + ',x)', expression, False, True)
        expect(c, 'normal(subst(diff(ans,x),x,' + point + '))', slope, False, True)
    print('PASS DEG primitives: exact units and three independent derivatives')


def areas(path):
    import math
    c = Calc(path)
    tag, calls = hit(c, 'hpCertifiedArea')
    n = 0
    for g in (False, True):
        for body in ('(1-x^2)^(-1/2)', '1/sqrt(1-x^2)'):
            for bounds, result in [
                    ('0,1','1/2*pi'), ('-1,1','pi'), ('1,0','-1/2*pi'),
                    ('1,-1','-pi'), ('1/2,-1/2','-1/3*pi'), ('-1/2,0','1/6*pi')]:
                e = 'int(' + body + ',x,' + bounds + ')'
                got = expect(c, e, result, False, g)
                assert run(c, 'ans', False, g) == got, (e, got)
                n += 1
                assert len(calls) == n, (e, calls, n)
        for e, result in [('int(1/(9+4*x^2),x,0,3/2)', '1/24*pi'),
                          ('int(1/sqrt(9-4*x^2),x,3/4,-3/4)', '-1/6*pi'),
                          ('int(1/sqrt(4-(2*x-1)^2),x,0,1)', '1/6*pi')]:
            expect(c, e, result, False, g)
            n += 1
            assert len(calls) == n, (e, calls, n)
        for body, inverse in [('1/(1+x^2)', math.atan), ('1/sqrt(1-x^2)', math.asin)]:
            e = 'int(' + body + ',x,1/3,2/3)'
            got = run(c, e, False, g)
            assert got[0] == 0 and not got[1].startswith('['), (e, got)
            value = run(c, 'evalf(ans)', False, g)
            assert value[0] == 0 and abs(float(value[1]) - (inverse(2/3)-inverse(1/3))) < 1.e-11, (e, value)
            n += 1
            assert len(calls) == n, (e, calls, n)
        expect(c, 'int(1/sqrt(1-x^2),x,1,1)', '0', False, g)
        assert len(calls) == n
    print('PASS', n, 'exact real intervals, limits, reversed bounds, angle units and Ans')
    return tag


def outside(path):
    c = Calc(path)
    tag, calls = hit(c, 'hpCertifiedArea')
    expect(c, 'q:=49', '49')
    for body in ('(1-x^2)^(-1/2)', '1/sqrt(1-x^2)'):
        for bounds in ('0,2','2,0','-2,2','2,3'):
            expect(c, '25/43', '25/43', False, True)
            e = 'int(' + body + ',x,' + bounds + ')'
            got = run(c, e, False, True)
            assert got[0] != 0 and 'RAD' in got[1], (e, got)
            expect(c, 'ans', '25/43', False, True)
            expect(c, 'q', '49', False, True)
            expect(c, 'sin(30)', '1/2', False, True)
        got = run(c, 'int(' + body + ',x,0,2)')
        assert got[0] == 0 and 'i' in got[1] and not got[1].startswith('['), got
    assert not calls, calls
    print('PASS non-real bounds: no real shortcut, DEG refusal keeps Ans and q; native RAD branch')


def guard_branches(path, baseline):
    # Compare visible state for controls, not for corrected negative-half-power integrals.
    n = 0
    for setup in ('', 'complex_mode(1)', 'complex_variables(1)'):
        a, b = Calc(baseline), Calc(path)
        _, calls = hit(b, 'hpCertifiedArea')
        if setup:
            assert run(a, setup) == run(b, setup)
        for deg in (False, True):
            for e in ('sqrt(-1)', 'sqrt(-9)', '1/sqrt(-3)', '(-3)^(-1/2)',
                      'sqrt(-1+x^2)', 'sqrt(1-x^2)', 'sqrt(-1)*sqrt(-1)', 'ans'):
                expected, got = run(a, e, False, deg), run(b, e, False, deg)
                assert got == expected, (setup, deg, e, expected, got)
                n += 1
        assert not calls, calls
    print('PASS', n, 'ordinary complex and real root controls unchanged')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf')
    p.add_argument('--baseline')
    opts=p.parse_args()
    path=opts.elf
    tag=compact(path)
    cancel(path,tag)
    slopes(path)
    mode(path)
    anchors(path)

    unit_slopes(path)
    area_tag=areas(path)
    cancel(path, area_tag, b'int((1-x^2)^(-1/2),x,0,1)')
    outside(path)
    if opts.baseline:
        guard_branches(path, opts.baseline)
