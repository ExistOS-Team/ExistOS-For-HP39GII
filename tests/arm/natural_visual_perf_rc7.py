#!/usr/bin/env python3
"""Compare geometry-preserving projection changes using real ARM key paths."""
from argparse import ArgumentParser
from contextlib import redirect_stdout
from hashlib import sha256
from io import StringIO
from pathlib import Path
import json
import re

from natural_polish_perf import profile
from natural_visual_map_rc7 import trace

CASES=(
    ('fraction_vertical','((123456)/(987654))+2','UP F1 SH LEFT RIGHT RIGHT RIGHT','DOWN UP '*10),
    ('fraction_horizontal','((123456)/(987654))+2','UP F1 SH LEFT RIGHT RIGHT RIGHT','RIGHT '*10+'LEFT '*10),
    ('calculus_vertical','int(123,x,123,567)','UP F1 LEFT LEFT LEFT','UP DOWN '*10),
    ('calculus_horizontal','int(x^3,x,-1,1)+sum(x^2,x,1,10)','UP F1 SH LEFT','RIGHT '*12+'LEFT '*12),
    ('plain',None,'1','PLUS 2 TIMES 3 MINUS 4 '*4),
)

def check(a,b):
    receipt={'old_elf':sha256(a.read_bytes()).hexdigest(),'new_elf':sha256(b.read_bytes()).hexdigest()}
    names=('instructions','lcd_rect_pixels','lcd_packed_pixels','lcd_callbacks')
    for tag,seed,warm,keys in CASES:
        x,y=(trace(e,warm+' '+keys,seed) for e in (a,b))
        assert x==y,(tag,len(x),len(y))
        v,w=(profile(e,seed,warm,keys) for e in (a,b))
        assert v[1:]==w[1:],(tag,v,w)
        change=(w[0]/v[0]-1)*100
        print(tag,len(x),'bit-identical frames',v,w,round(change,2),'percent')
        receipt[tag]={'identical_frames':len(x),'old':dict(zip(names,v)),'new':dict(zip(names,w)),
                      'instruction_change_percent':change}
    deep='int('*13+'123'+',x,0,1)'*13
    seq='UP F1 '+'LEFT '*15+'UP DOWN UP DOWN'
    refs=[]
    ui=[]
    for e in (a,b):
        with redirect_stdout(StringIO()) as log:
            refs.append(trace(e,seq,deep))
        m=re.search(r'stack bytes touched UI/worker (\d+) (\d+)',log.getvalue())
        assert m,log.getvalue()
        ui.append(tuple(map(int,m.groups())))
    assert refs[0]==refs[1] and len(refs[0])>=19,(len(refs[0]),len(refs[1]))
    assert all(a<=3700 for a,b in ui),ui
    print(len(deep),'byte nested stress:',len(refs[0]),'identical frames; UI/worker stack old/new',ui,
          '(simulator, excludes RTOS/exception frames)')
    receipt['nested_stress']={'length':len(deep),'identical_frames':len(refs[0]),'stack_old_new':ui}
    return receipt

if __name__=='__main__':
    p=ArgumentParser(description=__doc__)
    p.add_argument('old',type=Path)
    p.add_argument('new',type=Path)
    p.add_argument('--out',type=Path)
    x=p.parse_args()
    r=check(x.old,x.new)
    if x.out: x.out.write_text(json.dumps(r,indent=2)+'\n')
