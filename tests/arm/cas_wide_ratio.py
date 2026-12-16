#!/usr/bin/env python3
"""Portable ARM check of live exact ratio previews and safe long-output elision."""
import argparse
from numeric import Calc,begin,take
from fd import session,H,FatFs,snapshot,frames,DEC
from unicorn import UC_HOOK_CODE
R='(2^1400+1)/(3*2^1400+5)'
LONG='Result too long - use ans'
def run(c,e,d=False):
    begin(c,e,d,False);c.worker();return take(c)
def hit(c):
    calls=[]
    def add(u,pc,n,name):calls.append(name)
    for k,v in c.sym.items():
        if k=='mp_toradix' or ('calc_ratio_preview' in k and 'formatBound'in k):
            c.u.hook_add(UC_HOOK_CODE,add,'radix'if k=='mp_toradix'else'round',begin=v&~1,end=v&~1)
    c.u.ctl_flush_tb()
    return calls
def nominal(path):
    n=0
    for sci in (0,1):
        for d in range(1,14):
            c=Calc(path);calls=hit(c)
            assert run(c,f'Digits({d})')[1]==str(d)
            assert run(c,f'scientific_format({sci})')[1]==str(sci)
            vals='3'+('.'+'3'*(d-1)if d>1 else '')+'e-1'if sci else '0.'+'3'*d
            calls.clear();r=run(c,R)
            assert r==(5,LONG,vals)and calls==['round','round'],(sci,d,r,calls)
            assert run(c,'ans')==r
            assert run(c,'numer(ans)-(2^1400+1)')[:2]==(0,'0')
            assert run(c,R)==r and run(c,'denom(ans)-(3*2^1400+5)')[:2]==(0,'0')
            n+=1
    print('PASS',n,'AUTO/SCI widths, rounder called twice, exact numerator/denominator and Ans preserved')
def edges(path):
    c=Calc(path);calls=hit(c)
    tests=[
        ('(2^1282+1)/(2^1282-1)','1'),
        ('-(2^1900+3)/(7*2^1900+4)','-0.142857142857'),
        ('(2^1950+39)/(2^1950+71)','1'),
        ('(2^1632+1)/(2^612+1)','1.12355820929e307'),
        ('(2^613+1)/(2^1632+1)','1.78005908681e-307'),
        ('(2^612+1)/(2^1632+1)',''),
        ('(2^1700+1)/(2^530+1)',''),
        ('(1234567890125*2^1320+1)/(10^12*2^1320+3)','1.23456789012'),
        ('(1234567890125*2^1320+7)/(10^12*2^1320+3)','1.23456789013'),
        ('(1234567890125*2^1320+2^1300)/(10^12*2^1320+3)','1.23456789013'),
        ('(1234567890125*2^1320-2^1300)/(10^12*2^1320+3)','1.23456789012'),
        ('2^3800',''),('2^3000+1',''),('250!',''),('binomial(1600,800)',''),('Beta(700,700)','')]
    for e,v in tests:
        calls.clear();r=run(c,e)
        assert r==(5,LONG,v) and 'radix'not in calls,(e,r,calls)
    for e,out in [('10^400','10^400'),('-10^400','-10^400'),('10^(-310)','10^(-310)'),('-10^(-410)','-10^(-410)')]:
        calls.clear();r=run(c,e)
        assert r[:2]==(0,out) and 'radix'in calls,(e,r,calls)
    print('PASS',len(tests),'long or near-half ratios and large integers; four signed decimal-power shorthands retained')
def ui(path):
    e=R.encode();seed=b'E\t'+e+b'\t0\n'
    failed=b'!\t'+e+b'\tResult too long - use ans\n'
    for switch in (False,True):
        v=FatFs({H:snapshot(1,seed)});frames.clear()
        keys='UP F1 ENTER . . F3 F3 F3 ON '+(DEC if switch else '')+'SH ENTER ENTER . . '+('1 SLASH 3 ENTER . . F3'if switch else 'F3 F3')
        req,changes,pause=session(path,keys,v)
        assert req==[(e,0),(b'ans',int(switch))]+([(b'1/3',1)]if switch else []),(req,switch)
        assert changes==([1]if switch else []) and not pause
        assert frames[5]==frames[7] and frames[5]!=frames[6],len(frames)
        rest=b'A\tans\t0.333333333333\nA\t1/3\t0.333333333333\t1/3\n'if switch else b'!\tans\tResult too long - use ans\n'
        assert v.files['/calc_history.bak']==snapshot(2,seed+failed+rest),v.files['/calc_history.bak']
    c=Calc(path)
    q=next(k for k in c.sym if 'calc_ratio_preview'in k and 'formatBound'in k)
    v=FatFs({H:snapshot(1,seed)})
    keys='4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
    req,h,pause=session(path,keys,v,hold=3,skip=1,pause_at=(q,2))
    assert req==[(b'43/47',0),(e,0),(b'ans',0)] and not h and len(pause)==4 and pause[0]==pause[1]
    lines=b'E\t43/47\t43/47\t0.914893617021\nE\tans\t43/47\t0.914893617021\n'
    assert v.files['/calc_history.bak']==snapshot(2,seed+lines)
    print('PASS physical F3 alternates without compute; DEC opt-in, unchanged code-5 history, ON at second bound retains 43/47')
def paired(path,base):
    n=0
    samples=['1/7','-43/47','2^849','10^253','10^254','10^255','10^510',
             '10^(-253)','-10^(-518)','-2^800','1/(2^850+1)','(2^560+1)/(2^470+9)',
             '2^4096','2^4070','2^4048','2^3000+1','(2^2090+1)/(2^2090+3)',
             '(2^1033+1)/(2^1000+3)','(2^1279+3)/(2^1279+5)','binomial(1600,800)','Beta(700,700)',
             '((2^1450+1)/(3*2^1450+5))^2','sqrt(2)+sqrt(3)']
    for i,e in enumerate(samples):
        if not i%5:c=Calc(path);o=Calc(base)
        for text in (e,'ans','43/47'):
            a=run(o,text);b=run(c,text)
            assert a==b,(e,text,a,b)
            n+=1
    print('PASS',n,'unchanged direct, replay and recovery outputs vs reference')
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf');p.add_argument('groups',nargs='*');p.add_argument('--baseline')
    a=p.parse_args()
    for k in a.groups or ['edges','ui','nominal']:globals()[k](a.elf)
    if a.baseline:paired(a.elf,a.baseline)
