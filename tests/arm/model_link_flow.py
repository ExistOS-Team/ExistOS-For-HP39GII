#!/usr/bin/env python3
"""Real ARM FIFO model-link comparison: source edit, derived views, Calc return.

Run against R1 sealed and R2 candidates; old routes reconstruct through hub,
new routes return to source and preserve active view, range and gain.
"""
import argparse, hashlib, math, json
from pathlib import Path
from system_analysis_flow import observe_run,history,numeric,has_close
from editor import replay
from edition import png

def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def count(k):return sum(x!='.' for x in k.split())
def keys(p,l,seq):return observe_run(p,l,False,seq,True)
def numtext(frame,w):
    for t in frame[2]:
        try:
            if math.isclose(float(t),w,rel_tol=4e-7,abs_tol=1e-10):return True
        except ValueError:pass
    return False
def result(d,v):
    h=history(d)
    assert h and h[-1][0]=='E' and has_close(numeric(h[-1][1]),v),(h,v)
    return h
def metric(p,l,seq):
    full='SH F5 '+seq
    if l:return {'keys':count(full),'route':full}
    r,h=replay(p,full,insns=True)
    return dict(keys=count(full),route=full,instructions=sum(f.work for f in r),pixels=sum(f.pixels for f in r))
Q='SH F4 1 0 0 0 '
Q1='SH F4 1 '
def paired(old,new,l,out):
    cases=[
      ('rc-phase-edit',
       '6 3 MATH F2 '+Q+'F6 F3 F6 3 2 MATH F2 '+Q+'F5 ENTER . .',
       '6 3 MATH F2 '+Q+'F6 F3 2 MATH '+Q+'F5 ENTER . .',
       -45.,-math.degrees(math.atan(2))),
      ('step-damping-edit',
       '6 4 F2 2 MATH MATH 1 '+Q1+'F6 F3 F6 4 DOWN DOWN 1 MATH MATH 1 '+Q1+'F5 ENTER . .',
       '6 4 F2 2 MATH MATH 1 '+Q1+'F6 F3 DOWN DOWN 1 MATH '+Q1+'F5 ENTER . .',
       20*math.log10(2),0.),
      ('return-from-calc-change-C',
       '6 3 2 MATH F2 '+Q+'F5 ENTER . . SH F5 6 3 2 DOWN 3 MATH F2 '+Q+'F5 ENTER . .',
       '6 3 2 MATH F2 '+Q+'F5 ENTER . . SH F5 6 3 DOWN 3 MATH '+Q+'F5 ENTER . .',
       -math.degrees(math.atan(2)),-math.degrees(math.atan(6))),
    ]
    report={}
    for name,op,np,a,b in cases:
        shots=[]
        for elf,seq in ((old,op),(new,np)):
            d,rows=keys(elf,l,seq);h=result(d,b)
            assert any(numtext(row,a) for row in rows),(name,a)
            assert any(numtext(row,b) for row in rows),(name,b)
            if name=='return-from-calc-change-C':
                assert len(h)>=2 and has_close(numeric(h[-2][1]),a),h
            shots.extend([row[1] for row in rows if row[0] in ('0','1') and (('At value','指定值')[l] in row[2]) and (numtext(row,a) or numtext(row,b))][-2:])
        report[name]={'old':metric(old,l,op),'new':metric(new,l,np),'expected':[a,b]}
        if shots:png(out/f'{name}-{l}.png',shots,2,2)
        print('PASS compared',name,l,report[name],flush=True)
    return report
def extras(p,l,out):
    checked=[]
    # Free H(s)=5/(s+4) persists while linked RC and after output insertion.
    seq='6 1 5 DOWN 4 F6 3 2 MATH '+Q+'F5 ENTER . . SH F5 F2 F3 '+Q1+'F5 ENTER . .'
    d,rows=keys(p,l,seq);h=result(d,20*math.log10(5/math.sqrt(17)))
    assert has_close(numeric(h[-2][1]),20*math.log10(1/math.sqrt(5))),h
    checked.append('free draft preserved across linked paste')
    # Physical K0 and assumed external Kf remain independently editable.
    seq='6 4 F2 2 MATH MATH F3 3 F4 F6 4 MATH F5 ENTER . .'
    d,rows=keys(p,l,seq);result(d,(-.5,-math.sqrt(51)/2))
    assert any('Kf=' in r[2] for r in rows),(l,'missing Kf tag')
    checked.append('K0 edit preserves Kf and closed pole view')
    # RC and Step have separate Kf/mode preferences. On reopening RC, its
    # own source gain (2, not Step's 3) determines closed pole -3000.
    seq='6 3 MATH MATH F3 2 F4 F6 F6 4 MATH MATH F3 3 F4 F6 F6 3 MATH F5 ENTER . .'
    d,rows=keys(p,l,seq);result(d,(-3000,0));checked.append('source Kf isolation')
    # User-edited lower frequency bound remains; upper and duration defaults
    # respond to the changed RC tau.
    seq='6 3 MATH F4 2 0 F5 F3 2 MATH F4'
    _,rows=keys(p,l,seq)
    for w in (20,50000,.016):assert numtext(rows[-1],w),(w,rows[-1][2])
    checked.append('manual/default range ownership')
    png(out/f'window-{l}.png',[rows[-1][1]],2,1)
    # Derived coefficient screen allows reading but refuses edits.
    seq='6 3 MATH MATH F4 9 F3 '+Q+'F5 ENTER . .'
    d,rows=keys(p,l,seq);result(d,20*math.log10(1/math.sqrt(2)))
    label=('Derived H = N/D (read-only)','计算模型 H=N/D（只读）')[l]
    assert any(label in r[2] for r in rows)
    checked.append('derived table read-only')
    # Transfer read-only derived row to Calc, full actual coefficient list.
    seq='6 3 MATH MATH F4 SH LP APPS SH RP ENTER . .'
    d,rows=keys(p,l,seq);result(d,(1,));checked.append('derived row export')
    # Nontrivial source precision, linked result computed with full double.
    r,c=1.234567890123,2.345678901234
    def typed(v):return ' '.join('DOT' if t=='.' else t for t in v)
    seq='6 3 '+typed(str(r))+' DOWN '+typed(str(c))+' MATH '+Q+'F5 ENTER . .'
    d,rows=keys(p,l,seq);got=float(numeric(history(d)[-1][1]))
    want=-10*math.log10(1+(r*c)**2)
    assert math.isclose(got,want,rel_tol=8e-12,abs_tol=8e-12),(got,want)
    checked.append('derived model numerical precision')
    # E12 design applies the actual nominal component, not ideal target.
    seq='6 2 2 DOWN 1 0 0 F3 F4 MATH '+Q+'F6 F3 1 MATH MATH 5 SH F4 0 DOT 0 0 1 F5 ENTER . .'
    d,rows=keys(p,l,seq);result(d,-math.expm1(-.5))
    assert any(numtext(r,-10*math.log10(1+1.64**2)) for r in rows)
    checked.append('E12 design -> actual RC -> edit component -> step')
    # Same hypothetical external loop, changed physical RC, crossing frequency
    # changes but PM and Kf are unchanged; closed step derives new tau.
    seq='6 3 MATH MATH F3 2 F2 F6 2 MATH MATH 5 SH F4 0 DOT 0 0 1 F5 ENTER . .'
    d,rows=keys(p,l,seq);result(d,(2/3)*(-math.expm1(-1.5)))
    for f in (1000*math.sqrt(3),500*math.sqrt(3)):
        assert any(numtext(r,f) and numtext(r,120) for r in rows),(f,[(r[0],r[2]) for r in rows])
    checked.append('linked margin -> R edit -> new crossing and closed step')
    # f is a readout coordinate, not an RC model coefficient.
    seq='6 3 DOWN DOWN BS MATH '+Q+'F5 ENTER . .'
    d,rows=keys(p,l,seq);result(d,20*math.log10(1/math.sqrt(2)));checked.append('blank frequency leaves R/C model usable')
    # High-pass step has a direct term: H(s)=tau*s/(1+tau*s).
    seq='6 3 F2 MATH MATH 5 SH F4 0 F5 ENTER . .'
    d,rows=keys(p,l,seq);result(d,1.);checked.append('high-pass direct term')
    # Free feedback gain is independent as well as the free N,D.
    seq='6 1 5 DOWN 4 F5 F3 3 F1 F6 3 2 MATH '+Q+'F5 ENTER . . SH F5 F2 F5 F3 F5 '+Q1+'F5 ENTER . .'
    d,rows=keys(p,l,seq);result(d,20*math.log10(15/math.sqrt(17)));checked.append('independent free K retained')
    # Manual ranges and source values survive insertion back into Calc.
    seq='6 3 MATH F4 2 0 F5 '+Q+'F5 ENTER . . SH F5 6 3 DOWN 2 MATH F4'
    _,rows=keys(p,l,seq)
    for w in (20,50000,.016):assert numtext(rows[-1],w),(w,rows[-1][2])
    checked.append('manual range retained across Calc')

    for k in checked:print('PASS',l,k,flush=True)
    return checked

if __name__=='__main__':
    a=argparse.ArgumentParser();a.add_argument('old',type=Path);a.add_argument('new',type=Path);a.add_argument('out',type=Path);a.add_argument('--quick',action='store_true');p=a.parse_args()
    p.out.mkdir(parents=True,exist_ok=True);r={'old':sha(p.old),'new':sha(p.new),'runs':[]}
    for l in ((0,) if p.quick else (0,1)):
        r['runs'].append(dict(lang=l,paired=paired(p.old,p.new,l,p.out),extras=extras(p.new,l,p.out)))
        (p.out/'summary.json').write_text(json.dumps(r,ensure_ascii=False,indent=2)+'\n')
    print('PASS linked physical workflows',flush=True)
