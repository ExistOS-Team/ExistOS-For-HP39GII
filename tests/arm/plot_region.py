"""PLOT 7 box / PLOT 8 sampled shading. Actual Calc keypad, RPN and graphics.
Only compare two images of the same version using --control: full repaint
vs reversible selection layer. No flash, LCD timing, scheduler or wall time.
"""
import argparse,math,hashlib
from pathlib import Path
from keypad import run,KEYS
from fatfs import FatFs
from integral import Form
from selection import EXPLICIT,MIXED
from unicorn import UC_HOOK_CODE

SIMPLE="X X2 PLOT . ."
TWO="SYMB ENTER ENTER DOWN COS X ENTER . . PLOT . . 1 ."
CIRCLE="SYMB ENTER F1 X X2 PLUS F3 X2 F4 1 ENTER . PLOT . ."
POLE="1 SLASH X PLOT . ."
CASES={
    'corners':(SIMPLE,'7 RIGHT SH RIGHT DOWN F1 UP LEFT F3 RIGHT DOWN F4 F6'),
    'move':(TWO,'7 F2 '+'RIGHT '*9+'DOWN '*7+'F2 F1 RIGHT F1 LEFT ON'),
    'zoom':(SIMPLE,'7 LEFT LEFT UP F1 RIGHT DOWN ENTER . . RIGHT NUM F6'),
    'implicit':(CIRCLE,'7 F1 LEFT UP F5 . . RIGHT'),
    'unsupported':(CIRCLE,'8 .'),
    'interval':(SIMPLE,'8 RIGHT F1 SH LEFT F5 ENTER . F4 F5 . F6'),
    'axis':(SIMPLE,'8 F4 F5 F6'),
    'gap':(TWO,'8 F3 F3 F3 DOWN F4 LEFT F1 RIGHT F3 F3 F5 F6'),
    'team':(EXPLICIT,'8 3 F3 UP 2 F3 4 F3 F2 RIGHT RIGHT DOWN LEFT 1 F4 F4 F6'),
    'pole':(POLE,'8 F3 F2 LEFT UP F3 RIGHT RIGHT RIGHT F3 VIEWS'),
    'mixed':(MIXED,'8 2 1 UP F3 F3 F3 F6'),
    'quit':(SIMPLE,'7 APPS'),
    'letter':('PLOT . .','7 SH LEFT RIGHT F1 F3 SH DOWN DOWN F6'),
    'round':(SIMPLE,'8 F6 7 F6 8 ON 7 VIEWS'),
    'rail':(SIMPLE,'8 '+'RIGHT '*18+'F1 '+'LEFT '*20+'ON'),
    'gate':(TWO,'8 F3 F4 F2 SHIFTKEY LEFT F6'.replace('SHIFTKEY','SH'))
}
CLOSED={'corners','move','interval','axis','gap','team','pole','mixed','letter','round','rail','gate'}
def evaluate(elf,capture=None,ticker=None):
    out={}
    for name,(prefix,commands) in CASES.items():
        print('BEGIN',name,flush=True)
        energy=[];now=None;m=Form();disk=FatFs();fetch=[]
        def watch(c,k,fb):
            nonlocal now
            m(c,k,fb)
            if k is None:
                now=ticker(c.u) if ticker else None
                def sample(u,pc,size,data):
                    fetch.append(len(m.ticks))
                fn=[v&~1 for nm,v in c.sym.items() if nm.startswith('_ZNK10CalcEngine12evalPlotFast')]
                assert len(fn)==1
                c.u.hook_add(UC_HOOK_CODE,sample,begin=fn[0],end=fn[0])
            energy.append(now.read() if ticker else 0)
        run(elf,disk,prefix+' '+commands+' HOME',observe=watch)
        assert not disk.files and not disk.writes
        start=len(prefix.split())
        rows=m.ticks[start:]
        frames=[q[3]for q in rows]
        assert [q[0]for q in rows]==commands.split()
        initial=m.ticks[start-1][3]
        if name in CLOSED:
            assert initial==frames[-1] and initial!=frames[0],(name,len(frames))
        if name=='unsupported':
            assert any(b'Shade needs' in msg for msg in m.messages),m.messages
        if name=='zoom':
            assert initial!=frames[-1] and start+7 in fetch,(start,fetch)
        if name=='implicit':assert initial!=frames[-1]
        if name in CLOSED:assert not [i for i in fetch if i>=start],(name,start,fetch)
        if name=='interval':
            assert [r[:3]for r in m.results]==[(5,1,0)]*2,m.results
            a,b=(-6.5+13*i/255 for i in (68,190))
            expected=(b**3-a**3)/3
            assert abs(m.results[0][5]-expected)<1e-10 and abs(m.results[1][5]+expected)<1e-10
        else:assert not m.results,(name,m.results)
        if capture:
            for j,(key,_,_,pic)in enumerate(rows):capture(name,j,key,pic)
        moves=[j for j,(key,_,_,_) in enumerate(rows)if key in ('LEFT','RIGHT','UP','DOWN') and name in CLOSED]
        hits=sum(rows[j][1]for j in moves)
        pixels=sum(m.area[start+j]for j in moves)
        insns=sum(energy[start+j+1]-energy[start+j]for j in moves)
        observed=dict(frames=[hashlib.sha256(x).hexdigest()for x in frames],
                      data=[r[5]for r in m.results],fast=[i-start for i in fetch if i>=start],
                      nav=len(moves),blocks=hits,pixels=pixels,insns=insns)
        out[name]=observed
        print('PASS',name,len(frames),'actions',len(moves),hits,pixels,insns,'results',observed['data'],flush=True)
    return out

def compare(a,b):
    assert a.keys()==b.keys()
    for tag in a:
        assert all(a[tag][k]==b[tag][k]for k in ('frames','fast','data','nav')),tag
    steps=sum(v['nav']for v in a.values())
    q={k:[sum(t[k]for t in src.values())for src in (a,b)]for k in ('blocks','pixels','insns')}
    print('SAME',len(a),'pairs',steps,'arrows',q,flush=True)
    for k,(x,y)in q.items():
        if k!='insns' or x:assert x>y>0,(k,x,y)
    return q
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--control',type=Path)
    a=p.parse_args();b=evaluate(a.elf)
    if a.control:compare(evaluate(a.control),b)
