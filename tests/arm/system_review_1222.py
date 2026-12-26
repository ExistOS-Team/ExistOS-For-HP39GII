"""Frozen v4.3 normal-device workload. Counts linked ARM instructions; not timing.
Use: system_review_1222.py SYS.ELF output.json (PYTHONPATH: arm-sim,tests/arm,tools).
Each workflow is new; no user volumes or external devices. Arithmetic repeats reuse the worker.
"""
from pathlib import Path
import argparse, contextlib, hashlib, io, json
from unicorn import UC_HOOK_CODE
from vrom_workflow import Counter
from desktop_panel import Desktop, Volume
from fd import FatFs, CFG, H
from natural_keys import SETUP
from keypad import run
from python_app import PythonKeys
from surface import Surface
from numeric import Calc, begin, take

def digest(b):return hashlib.sha256(b).hexdigest()
class Cost:
    def __init__(self,c):
        self.i=0;self.p=Counter(c)
        def retire(*args): self.i+=1
        c.u.hook_add(UC_HOOK_CODE,retire); c.u.ctl_flush_tb()
    def marker(self):return self.i
    def since(self,t):return self.i-t
    def row(self):return dict(instructions=self.i,model_page_reads=self.p.reads,model_faults=self.p.faults)
def desk(elf):
    v=Volume(); d=Desktop(elf,v,Cost)
    start=d.counter.row(); d.counter.i=0; pages=d.counter.p.reads; faults=d.counter.p.faults
    frames=[d.tick(k) for k in 'RIGHT DOWN LEFT UP F5 DOWN UP HOME F2 HOME'.split()]
    r=d.counter.row();r['model_page_reads']-=pages;r['model_faults']-=faults
    return dict(**r,frame=digest(b''.join(frames)),pixels=sum(z[1] for z in d.cost)),start
def calc(elf,keys):
    meter=None; frames=[]; fs=FatFs({CFG:SETUP})
    def observe(c,k,fb):
        nonlocal meter
        if k is None:meter=Cost(c)
        else:frames.append(bytes(c.u.mem_read(fb,128*127)))
    with contextlib.redirect_stdout(io.StringIO()):run(elf,fs,keys+' HOME',settings=True,observe=observe)
    return dict(**meter.row(),frames=digest(b''.join(frames)),history=digest(fs.files.get(H,b'')))
def py(elf):
    w=PythonKeys(elf,{'/a.py':b'1\n'*500+b'print(1)\n'})
    m=Cost(w.c); h=hashlib.sha256()
    for k in ('DOWN ENTER F1 SH DOWN '+'UP '*6+'DOWN '*6+'F5').split():h.update(w.tick(k))
    result=w.execute();assert result==b'1';w.finish()
    return dict(**m.row(),frames=h.hexdigest(),result=result.decode())
def surf(elf):
    w=Surface(elf,direct=True); m=Cost(w.c); h=hashlib.sha256()
    image=w.settle(); h.update(image)
    for k in ('RIGHT','LEFT'):h.update(w.tick(k))
    assert w.image()==image;w.finish();return dict(**m.row(),frames=h.hexdigest())
def maths(elf):
    cases=[('sin(pi/6)',False),('1/3+1/7',False),('diff(x^3+2*x,x)',False),
           ('int(x^2,x,0,3)',False),('det([[1,2],[3,4]])',False),('mean([2,3,7])',False)]
    c=Calc(elf);m=Cost(c); answers=[]
    for expr,dec in cases:
        begin(c,expr,dec,False); c.worker(); ans=take(c); assert ans[0]==0, (expr,ans);answers.append(ans[1])
    assert answers[0:2]==['1/2','10/21'] and answers[3:]==['9','-2','4'],answers
    return dict(**m.row(),answers=answers)
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('out',type=Path);a=p.parse_args()
    out={}
    out['desktop_10keys'],out['desktop_init']=desk(a.elf)
    for k,line in [('natural_fraction','1 ABC 2 RIGHT PLUS 1 ABC 3 ENTER . .'),
       ('history','2 PLUS 3 ENTER . . 4 TIMES 5 ENTER . . UP DOWN'),
       ('plot_2d','SYMB ENTER ENTER DOWN X X2 ENTER . . PLOT . . RIGHT LEFT NUM DOWN UP')]:
        out[k]=calc(a.elf,line)
    out['python']=py(a.elf);out['plot_3d']=surf(a.elf);out['maths_6']=maths(a.elf)
    raw=json.dumps(out,indent=2,sort_keys=True);a.out.write_text(raw+'\n');print(raw,flush=True)
