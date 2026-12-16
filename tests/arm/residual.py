"""Read-only residuals: List NUM and Python show_data through real ARM UI paths."""
import argparse
import hashlib
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0 as R,UC_ARM_REG_SP as SP
from keypad import run
from fatfs import FatFs,PRIMARY,snapshot
from python_app import PythonKeys
from python_input import Prompt
from python_flow import repaint
from python_data import Reports


class Labels:
    def __init__(self,c):
        self.labels=[]
        self.jobs=self.evals=self.fits=0
        def text(u,pc,sz,data):
            y=u.reg_read(R+2)
            if y in (55,87,99):
                addr=c.read32(u.reg_read(SP)+12)
                s=bytes(u.mem_read(addr,48)).split(b'\0')[0].decode('ascii')
                assert len(s)<=39,(s,len(s))
                self.labels.append((y,s))
        def stats(*args):self.jobs+=1
        def engine(*args):self.evals+=1
        def fits(*args):self.fits+=1
        for symbol,fn in [('_ZN10UI_Display18draw_text_centeredEiiihhsPKc',text),
                          ('_ZN10CalcEngine11runStatsJobEv',stats),
                          ('_ZN10CalcEngine9beginEvalEPKcbb',engine),
                          ('_ZN10calc_stats9residualsERK9CalcStatsRNS_9ResidualsE',fits)]:
            if symbol not in c.sym:
                assert fn==fits
                continue
            pc=c.sym[symbol]&~1
            c.u.hook_add(UC_HOOK_CODE,fn,begin=pc,end=pc)
        c.u.ctl_flush_tb()

    def get(self,at=99):
        return next((x for k,x in reversed(self.labels) if k==at),None)


samples=[
    ('0,1,2,3,4','0,1,7,3,4','max |e| #3','#3 X=2 e=4'),
    ('1,1,2,2','0,10,4,5','max |e| #1','#1 X=1 e=-5'),
    ('2,2,2','1,2,3','Constant X: no unique fit',None),
    ('1,2,3','2,2,2','Constant Y: all residuals zero','#1 X=1 e=0'),
    ('2','1','Need at least two rows',None),
    ('1,3','4,5','Two points define the line','#1 X=1 e=0'),
    ('1,2,3,4','3,5,7,9','All residuals zero','#1 X=1 e=0'),
    ('0,0.1,0.2','1,1.1,1.2','Near roundoff: no reliable peak','#1 X=0 e=~0'),
    ('9007199254740987,9007199254740988,9007199254740989,9007199254740990,9007199254740991',
     '0,1,7,3,4','max |e| #3','#3 X=9007199254740989 e=4'),
    ('0,0,0,1','1.5e308,-1.5e308,-1.5e308,1.5e308','max |e| #1','#1 X=0 e=out of range')
]


def gather(path,x,y,keys):
    raw={PRIMARY:snapshot(11,('L1\t['+x+']\nL2\t['+y+']\n').encode())}
    v=FatFs(dict(raw))
    seen=[]
    p=None
    def inspect(c,k,fb):
        nonlocal p
        if k is None:
            p=Labels(c)
        elif len(seen) or k=='F4':
            seen.append((k,bytes(c.u.mem_read(fb,128*127)),p.get(55),p.get(87),p.get(99),p.fits))
    run(path,v,'SH 7 . NUM . 2 . '+keys+' F6 HOME',observe=inspect)
    assert p.jobs==2 and p.evals==0 and v.files==raw and not v.writes
    return seen


def list_rows(path,baseline):
    frames=[]
    for index,(x,y,hint,val) in enumerate(samples):
        seen=gather(path,x,y,'F4 F4 RIGHT UP DOWN RIGHT F4 F3 F4')
        assert hint in (seen[1][3] if val else seen[1][2]),(index,seen[1][2:])
        assert seen[0][1]==seen[6][1]==seen[8][1]
        if val:
            assert val in seen[3][4],(index,seen[3][4])
            assert seen[1][1]==seen[5][1]
            assert seen[1][5]==seen[5][5]==1
            n=len(x.split(','))
            assert seen[4][4].startswith(f'#{n} ')
        else:
            assert all(seen[1][1]==row[1] for row in seen[2:6])
        if baseline:
            old=gather(baseline,x,y,'F4 F3 F4')
            # The F4 label now describes the next page. Original graph and
            # fitted values within the report area must still match exactly.
            for a,b in zip(old[:3],(seen[0],seen[7],seen[8])):
                assert a[1][15*128:111*128]==b[1][15*128:111*128],index
        frames.extend(row[1] for row in seen[:9])
    print('PASS paired list views',len(samples),'datasets',len(frames),'frames',
          hashlib.sha256(b''.join(frames)).hexdigest()[:16])


def python_data(path):
    stacks=[]
    checked=0
    for x,y in [([0,1,2,3,4],[0,1,7,3,4]),([1,1,2,2],[0,10,4,5]),
                ([k/16 for k in range(24)],[(k*k+2*k-3)/8 for k in range(24)]),
                (list(range(24)),[4.0]*24)]:
        raw=f'show_data({x!r},{y!r})'.encode()
        w=PythonKeys(path,{'/fit.py':raw})
        w.tick('DOWN F5')
        assert not w.execute()
        out=w.frames[-1]
        seen,labels=Reports(w),Labels(w.c)
        scatter=repaint(w,'F4')
        seen.verify(4,x,y)
        data=seen.rows[-1][2]
        first=repaint(w,'F4')
        seen.verify(7,x,y)
        assert first!=scatter
        for key in ['RIGHT']*len(x)+['LEFT']*len(x)+['DOWN','UP','RIGHT','LEFT']:
            before=labels.fits
            frame=w.tick(key)
            assert labels.fits==before
            w.u.mem_write(w.c.sym['UIForceRefresh'],b'\1')
            assert frame==w.tick('.') and labels.fits==before+1
            assert seen.rows[-1][2]==data
            checked+=1
        if len(x)==5:assert labels.get()=='#3 X=2 e=4'
        row=seen.rows[-1][1]
        expected=w.frames[-1]
        repaint(w,'F4')
        assert seen.rows[-1]==(4,row,data)
        assert repaint(w,'F4')==expected
        assert w.tick('F6')==out and w.tick('F4')==expected
        assert w.tick('F3 F4 UP')==scatter
        assert all(r[2]==data for r in seen.rows)
        assert not seen.alloc and w.worker_done==1
        assert not labels.evals and not labels.jobs
        stacks.append(w.finish())

    # Representable data can have residuals smaller than the least
    # positive subnormal. Do not substitute a fabricated exact zero.
    w=PythonKeys(path,{'/tiny.py':b'show_data([0,1,2],[0,5e-324,0])'})
    w.tick('DOWN F5')
    assert not w.execute()
    seen,labels=Reports(w),Labels(w.c)
    w.tick('F4 F4')
    seen.verify(7,[0,1,2],[0,5e-324,0])
    assert labels.get()=='#1 X=0 e=below range'
    repaint(w,'UP')
    assert labels.get().startswith('#2 X=1 e=4.9406564584e-324')
    stacks.append(w.finish())

    # The trace uses only foreground input bytes between runs. Verify
    # recovery through rerun, EOF, cancellation, and a fresh data snapshot.
    w=Prompt(path,b'k=int(input("k? "))\nshow_data([0,1,2],[1,k,3])\nprint(k)')
    seen=Reports(w)
    w.tick('DOWN F5')
    for keys,n in [('9 ENTER',9),('4 ENTER',4),('1 0 2 4 ENTER',1024)]:
        assert w.interact([keys])==f'k? {n}\n{n}'.encode()
        repaint(w,'F4 F4 UP')
        seen.verify(7,[0,1,2],[1,n,3])
        assert seen.rows[-1][1]==1
        w.tick('F5')
    for key,expect in [('F4',b'EOFError'),('ON',b'Execution stopped')]:
        rows=len(seen.rows)
        assert expect in w.interact([key])
        assert w.tick('F4')==w.tick('F6 MATH') and len(seen.rows)==rows
        w.tick('F6 F5')
    assert w.interact(['8 ENTER'])==b'k? 8\n8'
    repaint(w,'F4 F4 UP')
    seen.verify(7,[0,1,2],[1,8,3])
    stacks.append(w.finish())
    print('PASS Python residuals',checked,'partial/full frames, cache, rerun, EOF, ON; stack UI/worker',
          *map(max,zip(*stacks)))


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--baseline')
    args=p.parse_args()
    python_data(args.elf)
    list_rows(args.elf,args.baseline)
