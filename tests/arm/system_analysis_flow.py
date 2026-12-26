#!/usr/bin/env python3
"""Real ARM key FIFO -> Study Desk -> native Calc history verification.

Screens use the actual 256x127 4bpp LCD framebuffer, not desktop plots.
Counts are ARM emulation work/pixels, not wall time, bus speed or power.
"""
import argparse, ast, hashlib, json, math, re
from pathlib import Path
from keypad import run
from wrap_feedback import volume
from edition import png
from editor import replay
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_SP

W=.01
def lp(w): return 1/(1+1j*w)
def db(z): return 20*math.log10(abs(z))
def deg(z): return math.degrees(math.atan2(z.imag,z.real))
def pair(z):return (z.real,z.imag)
def hs4(w):return 2/(1+1j*w)
def numeric(expr):
    # Calc may wrap a signed scalar in parenthesis; both are valid literals.
    x=ast.literal_eval(expr)
    return tuple(x) if isinstance(x,list) else x

def history(disk):
    b=disk.files.get('/calc_history.bak',disk.files.get('/calc_history.txt',b'')).decode()
    lines=b.splitlines()
    return [x.split('\t') for x in lines if not x.startswith('#')]

def has_close(got,want):
    if isinstance(want,tuple):
        return isinstance(got,tuple) and len(got)==len(want) and all(has_close(g,w) for g,w in zip(got,want))
    return isinstance(got,(float,int)) and math.isclose(got,want,rel_tol=2e-7,abs_tol=2e-9)

def observe_run(elf,lang,direct,keys,interpret=False):
    disk=volume(lang,bool(lang))
    seen=[]; drawn=[]
    def observe(c,key,fb):
        if key is not None:
            seen.append((key,bytes(c.u.mem_read(fb,128*127)),tuple(drawn)))
            drawn.clear()
            return
        if not interpret:return
        for name,off in (('_ZN10UI_Display13draw_text_rawEiihhsPKc',8),
                         ('_ZN10UI_Display18draw_text_centeredEiiihhsPKc',12),
                         ('_ZN10UI_Display17draw_text_clippedEiiihhsPKc',12)):
            pc=c.sym[name]&~1
            def draw(uc,*_,offset=off):
                ptr=c.read32(uc.reg_read(UC_ARM_REG_SP)+offset)
                if ptr:drawn.append(bytes(uc.mem_read(ptr,96)).split(b'\0')[0].decode('utf-8','replace').lstrip('\x1f'))
            c.u.hook_add(UC_HOOK_CODE,draw,begin=pc,end=pc)
    seq=('' if direct else 'SH F5 ')+keys
    run(elf,disk,seq+' HOME',settings=True,desk=direct,observe=observe)
    assert [k for k,*_ in seen]==seq.split(),(seq,[k for k,*_ in seen])
    return disk,seen

def cases():
    return [
        ('gain-first','6 1 F3 F5',db(lp(W))),
        ('gain-midpoint','6 1 F3 '+'UP '*5+'F5',db(lp(1))),
        ('phase-midpoint','6 1 F5 2 '+'UP '*5+'F5',-45.),
        ('nyquist-complex','6 1 F5 3 '+'UP '*5+'F5',(.5,-.5)),
        ('locus-midgain','6 1 F5 4 '+'UP '*2+'F5',(-2.6,0.)),
        ('locus-only-root-cycle','6 1 F5 4 MATH F5',(-1.,0.)),
        ('locus-complex-root-cycle','6 1 DOWN LEFT 0 LEFT 1 F5 4 MATH F5',(0.,1.)),
        ('step-midpoint','6 1 F5 5 '+'UP '*5+'F5',-math.expm1(-4)),
        ('pole','6 1 F5 6 F5',(-1.,0.)),
        ('phase-margin','6 1 2 F5 7 F5',120.),
        ('cubic-gm','6 1 1 6 DOWN LEFT 3 LEFT 3 LEFT 1 F5 7 DOWN F5',-20*math.log10(2)),
        ('cubic-pm','6 1 1 6 DOWN LEFT 3 LEFT 3 LEFT 1 F5 7 F5',180-3*math.degrees(math.atan(math.sqrt(16**(2/3)-1)))),
        ('imag-pole','6 1 DOWN LEFT 0 LEFT 1 F5 6 F5',(0.,-1.)),
        ('integrator-step','6 1 DOWN 0 F5 5 '+'UP '*5+'F5',4.),
        ('integrator-nyquist','6 1 DOWN 0 F5 3 '+'UP '*5+'F5',(0.,-1.)),
        ('feedthrough-step','6 1 LEFT 1 F5 5 F5',1.),
        ('negative-gain','6 1 NEG 2 F3 '+'UP '*5+'F5',db(-hs4(1))),
        ('rc-math-low','6 3 MATH F5',db(lp(.01))),
        ('rc-math-high','6 3 F2 MATH F5',db(1j*.01*lp(.01))),
        ('first-step-import','6 4 MATH '+'UP '*5+'F5',-math.expm1(-4)),
        ('second-step-import','6 4 F2 MATH '+'UP '*5+'F5',1-math.exp(-2)*(math.cos(2*math.sqrt(3))+math.sin(2*math.sqrt(3))/math.sqrt(3))),
    ]

def preserve_draft(elf,lang):
    for name, route in (
      ('invalid-improper','LEFT LEFT 1 F3 F5'),
      ('axis-pole','DOWN LEFT 0 LEFT 1 F3 '+'UP '*5+'F5'),
      ('no-crossing','F5 7 F5'),
      ('wide-step','F5 5 F4 1 0 0 0 F5 F5'),
    ):
        disk=volume(lang,bool(lang))
        run(elf,disk,'7 SH F5 6 1 '+route+' F6 F6 F6 F6 ENTER . . HOME',settings=True)
        h=history(disk)
        assert h and h[-1][:3]==['E','7','7'],(lang,name,h)
        print('PASS invalid/no-sample paste retains Calc draft',name,lang,flush=True)

def verify_numeric(elf,lang):
    for index,(name,keys,expected) in enumerate(cases()):
        direct=bool((index+lang)&1)
        d,frames=observe_run(elf,lang,direct,keys+' ENTER . .')
        h=history(d)
        assert h and h[-1][0]=='E',(name,lang,h)
        expr,result=h[-1][1:3]
        assert has_close(numeric(expr),expected),(name,lang,expr,expected)
        # Exact numeric vector/scalar can be simplified by CAS, but it must survive paste.
        assert result and result!='undef',(name,lang,result)
        print('PASS',name,lang,'desktop' if direct else 'Calc Lab',expr,result,len(keys.split()),flush=True)

def assert_off_grid_gap(row):
    # H(s)=1/(s²+2), positive frequencies .01..100. No grid point
    # coincides with the pole w=sqrt(2). Positive and negative real
    # limbs are disjoint. A false connecting line fills the horizontal
    # LCD gap and is easy to detect independently of textual labels.
    reals=[1/(2-(.01*10000**(i/60))**2) for i in range(61)]
    negative=max(x for x in reals if x<0)
    positive=min(x for x in reals if x>0)
    xmin,xmax=min(reals+[-1]),max(reals+[-1])
    project=lambda x:57+round(190*(x-xmin)/(xmax-xmin))
    # Choose an interior gap clear of the -1 reference and endpoints.
    # The physical open-gap near zero is narrow for this grid; instead
    # check if any long bridge actually fills the nearly entire axis.
    # Nyquist positive/negative frequency mirrors share a real-axis limb.
    y=27+26
    def pixel(x):
        b=row[1][y*128+x//2]
        return b&15 if x&1 else b>>4
    low,high=project(negative),project(positive)
    interior=[x for x in range(low+2,high-1) if abs(x-project(-1))>3]
    dark=sum(pixel(x)<=4 for x in interior)
    assert not interior or dark==0,('off-grid pole false cross-branch edge',low,high,dark)
    print('OFFGRID axis geometry',low,high,'dark_in_true_gap',dark,'gap_sample_pixels',len(interior),flush=True)

def verify_capture(elf,lang,out):
    keys='6 1 F3 F2 F2 F2 F2 F2 F2'
    _,frames=observe_run(elf,lang,False,keys+' .',True)
    captures=[('coefficients',frames[3]),*[(name,frames[i]) for i,name in enumerate(
        ('gain','phase','nyquist','locus','step','polezero','margins'),4)]]
    for name,row in captures:
        print('FRAME',name,lang,row[0],hashlib.sha256(row[1]).hexdigest(), '|'.join(row[2]),flush=True)
    assert len({row[1] for _,row in captures})==len(captures)
    if out:png(out.with_name(out.name+f'-{lang}.png'),[r[1] for _,r in captures],2,2)
    menu_frames=[]
    for name,keys in (
        ('engineering-hub','6'),
        ('analog-preset','6 3'),
        ('step-preset','6 4 F2'),
        ('mode-menu','6 1 F5'),
        ('range','6 1 F4'),
        ('custom-cubic','6 1 1 6 DOWN LEFT 3 LEFT 3 LEFT 1'),
    ):
        _,rows=observe_run(elf,lang,False,keys+' .',True)
        row=rows[-2]
        menu_frames.append(row[1])
        print('MENU',name,lang,'|'.join(row[2]),flush=True)
    if out:png(out.with_name(out.name+f'-menus-{lang}.png'),menu_frames,2,2)
    boundary=[
        ('invalid-improper','6 1 LEFT LEFT 1 F3'),
        ('axis-pole','6 1 DOWN LEFT 0 LEFT 1 F3 '+'UP '*5),
        ('wide-step','6 1 F5 5 F4 1 0 0 0 F5'),
        ('off-grid-axis-nyquist','6 1 DOWN 2 LEFT 0 LEFT 1 F5 3'),
        ('no-crossings','6 1 F5 7'),
        ('crossing','6 1 2 F5 7'),
    ]
    captures=[]
    for name,keys in boundary:
        _,rows=observe_run(elf,lang,False,keys+' .',True)
        row=rows[-2]
        captures.append(row[1])
        if name=='off-grid-axis-nyquist':assert_off_grid_gap(row)
        print('BOUNDARY',name,lang,hashlib.sha256(row[1]).hexdigest(),'|'.join(row[2]),flush=True)
    if out:png(out.with_name(out.name+f'-boundaries-{lang}.png'),captures,2,2)

def perf(elf,out):
    rows={}
    for name,keys in {
      'modal-default':'SH F5 6 1 F3 RIGHT LEFT F2 RIGHT LEFT F2 RIGHT LEFT F2 RIGHT LEFT F2 RIGHT LEFT F2 F2',
      'cubic-locus':'SH F5 6 1 DOWN LEFT LEFT LEFT 1 F5 4 RIGHT LEFT',
    }.items():
        ticks,h=replay(elf,keys,insns=True)
        assert not h
        assert [t.key for t in ticks]==keys.split()
        data=[dict(key=t.key,instructions=t.work,pixels=t.pixels) for t in ticks]
        for i,t in enumerate(ticks):
            if i>1 and t.key=='LEFT' and ticks[i-1].key=='RIGHT':
                assert t.frame==ticks[i-2].frame,(name,i,'right-left did not restore exact LCD')
                print('CURSOR',name,data[i-1],data[i],flush=True)
        rows[name]=data
        print('PERF',name,data,flush=True)
    if out:out.with_name(out.name+'-perf.json').write_text(json.dumps(rows,indent=2)+'\n')

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path);p.add_argument('--out',type=Path)
    p.add_argument('--capture-only',action='store_true');p.add_argument('--no-perf',action='store_true')
    a=p.parse_args()
    for lang in (0,1):
        if not a.capture_only:
            verify_numeric(a.elf,lang)
            preserve_draft(a.elf,lang)
        verify_capture(a.elf,lang,a.out)
    if not a.capture_only and not a.no_perf:perf(a.elf,a.out)
    print('PASS system analysis ARM user workflows and actual LCD frames',flush=True)
