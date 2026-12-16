#!/usr/bin/env python3
"""Real arc area: primary, boundary, phase, live-variable and ON regression (firmware, not desktop maths)."""
import argparse,math
from numeric import Calc,begin,take
from fd import session,FatFs,H,snapshot,DEC
from unicorn import UC_HOOK_CODE
def run(c,e,d=False,g=False):
    begin(c,e,d,g);c.worker();return take(c)
def expect(c,e,want,d=False,g=False):
    got=run(c,e,d,g);assert got[:2]==(0,want),(e,got,want);return got
def hit(c,name):
    tags=[s for s in c.sym if name in s and 'veneer' not in s and not s.startswith('__')]
    assert len(tags)==1,(name,tags)
    calls=[];a=c.sym[tags[0]]&~1
    c.u.hook_add(UC_HOOK_CODE,lambda *unused:calls.append(1),begin=a,end=a)
    c.u.ctl_flush_tb()
    return tags[0],calls
def numeric(got,ref,tol=6e-12):
    assert not got[0] and math.isclose(float(got[1]),ref,rel_tol=tol,abs_tol=0),(got,ref)
def panel(path):
    half=math.pi/12+math.sqrt(3)/8
    narrow=1.5895226798296318966008254684512389452364942902678e-7
    # Exact rational endpoints; no input conversion to float. Angle-free areas.
    test=[
        ('int(sqrt(1-x^2),x,0,1/2)',half),
        ('integrate(sqrt(1-x^2),x,1/2,0)',-half),
        ('int(sqrt(1-x^2),x=-3/5..3/5)',.48+math.asin(.6)),
        ('int(sqrt(1-x^2),x,-1,1)',math.pi/2),
        ('int(sqrt(1-x^2),x,32766/32767,1)',narrow),
        ('int(sqrt(x*(1-x)),x,0,1)',math.pi/8)]
    n=0
    for deg in (False,True):
        for dec in (False,True):
            c=Calc(path);_,calls=hit(c,'hpArcDecimal')
            for e,ref in test:
                z=run(c,e,dec,deg)
                assert z[0]==0 and '[' not in z[1],(e,dec,deg,z)
                if dec:numeric(z,ref)
                y=run(c,'evalf(ans)',False,deg)
                numeric(y,ref,7e-10 if '32766' in e and not dec else 6e-12)
                n+=1
            assert not dec or len(calls)==len(test),(deg,dec,len(calls))
            expect(c,'sin(30)' if deg else 'sin(pi/6)','1/2',False,deg)
    print('PASS',n,'half-circle, interval alias, direction, tangent and narrow values')
def guards(path,old=None):
    c=Calc(path)
    _,calls=hit(c,'hpArcDecimal')
    expect(c,'q:=42','42')
    for bounds in ('0,2','2,0','-2,2','2,3'):
        expect(c,'47/53','47/53',False,True)
        e='int(sqrt(1-x^2),x,'+bounds+')'
        y=run(c,e,False,True)
        assert y[0] and 'RAD' in y[1],(e,y)
        expect(c,'ans','47/53',False,True)
        expect(c,'q','42',False,True)
    for e in ('int(sqrt(1-x^2),x,2,3)','int(1/sqrt(1-x^2),x,2,3)'):
        y=run(c,e,True,True)
        assert y[0]==0 and 'i' in y[1] and '[' not in y[1],(e,y)
        if old:assert y==run(Calc(old),e,True,True)
    assert not calls
    expect(c,'assumptions:=[8,9]','[8,9]')
    expect(c,'int(sqrt(1-x^2),x,0,1/2)','0.478305738745',True,False)
    expect(c,'assumptions','[]')
    assert len(calls)==1
    print('PASS exact DEG refusal with old Ans and q; native DEC complex branch; assumptions')
    n=0
    if old:
        for setup in ('x:=0','x:=3/5','assume(x>0)','autosimplify(0)','complex_mode(1)','complex_variables(1)'):
            a=Calc(path);b=Calc(old);_,calls=hit(a,'hpArcDecimal')
            assert run(a,setup)==run(b,setup)
            e='int(sqrt(1-x^2),x,0,1/2)'
            assert run(a,e,True,True)==run(b,e,True,True)
            assert run(a,'x')==run(b,'x')
            assert not calls,(setup,calls)
            n+=1
        print('PASS',n,'bound, assumed, nondefault and complex contexts retain baseline')
def cancel(path):
    rows=[('hpArcDecimal',b'int(sqrt(1-x^2),x,32766/32767,1)',True),
          ('hpShortArc',b'int(sqrt(1-x^2),x,32766/32767,1)',False),
          ('hpArcEdge',b'int(sqrt(1-x^2),x,0,1/2)',False)]
    for name,e,dec in rows:
        tag,_=hit(Calc(path),name)
        seed=b'E\t'+e+b'\t0\n'
        v=FatFs({H:snapshot(1,seed)})
        keys=(DEC if dec else '')+'4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
        req,ch,pause=session(path,keys,v,hold=3,skip=1,pause_at=(tag,1))
        assert req==[(b'43/47',int(dec)),(e,int(dec)),(b'ans',int(dec))] and ch==([1]if dec else []),(req,ch)
        assert len(pause)==4 and pause[0]==pause[1]
        lines=b'A\t43/47\t0.914893617021\t43/47\nA\tans\t0.914893617021\n' if dec else b'E\t43/47\t43/47\t0.914893617021\nE\tans\t43/47\t0.914893617021\n'
        assert v.files['/calc_history.bak']==snapshot(2,seed+lines)
        print('PASS',name,'paused: F3 ignored and ON preserved Ans/history')
if __name__=='__main__':
    arg=argparse.ArgumentParser();arg.add_argument('elf');arg.add_argument('--baseline')
    o=arg.parse_args()
    panel(o.elf);guards(o.elf,o.baseline);cancel(o.elf)
