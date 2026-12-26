#!/usr/bin/env python3
"""Ordinary Lab engineering tools through both physical user entry points.
Linked ARM UI + worker + RAM-backed FatFs; not LCD bus or wall-clock evidence.
"""
from argparse import ArgumentParser
from pathlib import Path
import math
from keypad import run, KEYS
from wrap_feedback import volume
from edition import png

def rc_ref(r,c,f,high=False):
    ratio=2*math.pi*r*c*.001*f
    return (ratio if high else 1)/math.hypot(1,ratio)

def first(k,tau,t):return k*(-math.expm1(-t/tau))

def second(k,wn,zeta,t):
    # Independently integrate dimensionless time by RK4. Avoid duplicating
    # the candidate's piecewise analytic response formulas.
    end=wn*t
    n=max(1,math.ceil(end/.001)); h=end/n
    u,v=0.,0.
    def rhs(a,b): return b,k-a-2*zeta*b
    for _ in range(n):
        a,b=rhs(u,v);c,d=rhs(u+h*a/2,v+h*b/2)
        e,f=rhs(u+h*c/2,v+h*d/2);g,j=rhs(u+h*e,v+h*f)
        u+=h*(a+2*c+2*e+g)/6;v+=h*(b+2*d+2*f+j)/6
    return u

def cases():
    return [
        ('and','6 5 DOWN DOWN DOWN F5','1'),
        ('half','6 5 '+'F2 '*7+'DOWN DOWN DOWN F5','[0,1]'),
        ('full','6 5 '+'F2 '*8+'UP F5','[1,1]'),
        ('not','6 5 '+'F2 '*6+'F5','1'),
        ('wave_edit','6 5 F2 F2 F3 1 F5','[1,0,1,1,1,1,0,0]'),
        ('wave_sum_carry','6 5 '+'F2 '*8+'F3 F5','[[0,1,1,0,1,0,0,1],[0,0,0,1,0,1,1,1]]'),
        ('lp','6 3 F5',rc_ref(1,1,159.154943)),
        ('hp','6 3 F2 F5',rc_ref(1,1,159.154943,True)),
        ('rc_custom','6 3 2 DOWN 5 DOWN 1 0 F5',rc_ref(2,5,10)),
        ('hp_dc','6 3 DOWN DOWN 0 F2 F5',0.),
        ('rc_graph','6 3 F3 RIGHT F4 F5',rc_ref(1,1,159.154943*1.2589254117941673)),
        ('rc_reject','6 3 0 F5 F6 F6 F6 7','7'),
        ('first','6 4 F5',first(1,1,4)),
        ('first_end','6 4 F4 F5',first(1,1,8)),
        ('second','6 4 F2 F5',second(1,1,.5,4)),
        ('critical','6 4 F2 DOWN DOWN 1 F5',second(1,1,1,4)),
        ('negative','6 4 NEG 2 F3 F5',first(-2,1,4)),
        ('control_marker','6 4 F3 LEFT F5',first(1,1,8*29/60)),
        ('wide_numeric','6 4 DOWN DOWN 1 0 0 0 F3 F5',1.),
        ('removed_formula_key','6 F4 5 9 UP F5','[1,1]'),
        ('preserve','6 3 2 F6 4 F6 3 F5',rc_ref(2,1,159.154943)),
    ]

def check(elf,out=None,capture_only=False):
    images=[]; count=0
    for lang,natural in ((0,False),(1,True)):
        for index,(name,keys,expect) in enumerate([] if capture_only else cases()):
            # Cover standalone desktop Study Lab and Calc's Shift+F5 entry.
            direct=bool(index&1)
            disk=volume(lang,natural)
            seen=[]
            def observe(c,key,fb):
                if key is not None:seen.append((key,bytes(c.u.mem_read(fb,128*127))))
            run(elf,disk,('' if direct else 'SH F5 ')+keys+' ENTER . . HOME',
                settings=True,desk=direct,observe=observe)
            history=disk.files.get('/calc_history.txt',b'').decode().splitlines()
            assert len(history)>=2,(name,lang,keys,history)
            tag,expr,result,*_=history[-1].split('\t')
            assert tag=='E',(name,tag,result)
            if isinstance(expect,str):
                assert expr==expect,(name,expr,expect)
                assert result and result!='undef',(name,expr,result)
            else:
                assert math.isclose(float(expr.strip("()")),expect,rel_tol=2e-7,abs_tol=2e-10),(name,expr,expect)
                assert math.isclose(float(result),expect,rel_tol=2e-7,abs_tol=2e-10),(name,result,expect)
            count+=1
            print('PASS',name,lang,'desktop' if direct else 'Calc Lab',expr,result,flush=True)
        if not capture_only:
            # Former formula softkey has no command on the R4 engineering hub.
            # Verify both actual hub pixels and original Calc draft after closing.
            frames=[]
            disk=volume(lang,natural)
            def observe(c,key,fb):
                if key is not None:frames.append(bytes(c.u.mem_read(fb,128*127)))
            run(elf,disk,'7 SH F5 6 F4 F4 F6 F6 ENTER . . HOME',settings=True,observe=observe)
            assert frames[3]==frames[4]==frames[5],(lang,'F4 opened a page or altered the hub')
            history=disk.files.get('/calc_history.txt',b'').decode().splitlines()
            assert history[-1].split('\t')[:3]==['E','7','7'],(lang,history)
            print('PASS retired formulas F4 no-op preserves hub and Calc draft',lang,flush=True)
        # Capture frame examples from the actual firmware, not host drawings.
        for name,keys in (
            ('hub','SH F5 6'),
            ('truth','SH F5 6 5 '+'F2 '*8+'UP'),
            ('wave','SH F5 6 5 '+'F2 '*8+'F3 RIGHT F4'),
            ('rcform','SH F5 6 3'),
            ('bode','SH F5 6 3 F3'),
            ('phase','SH F5 6 3 F2 F3 F4'),
            ('stepform','SH F5 6 4 F2'),
            ('stepgraph','SH F5 6 4 F2 F3'),
            ('negative','SH F5 6 4 NEG 2 F3'),
            ('wide','SH F5 6 4 DOWN DOWN 1 0 0 0 F3'),
        ):
            frames=[]
            def observe(c,key,fb):
                if key is not None:frames.append(bytes(c.u.mem_read(fb,128*127)))
            run(elf,volume(lang,natural),keys+' . HOME',settings=True,observe=observe)
            # The final model frame before HOME is the active view.
            images.append(frames[-1])
            print('CAPTURE',name,lang,flush=True)
    if out:png(out,images,2,2)
    if capture_only:print('PASS',len(images),'actual engineering LCD captures')
    else:print('PASS',count,'engineering user workflows including restore, invalid input, retired formula and negative gain')

if __name__=='__main__':
    p=ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path);p.add_argument('--out',type=Path);p.add_argument('--capture-only',action='store_true')
    a=p.parse_args();check(a.elf,a.out,a.capture_only)
