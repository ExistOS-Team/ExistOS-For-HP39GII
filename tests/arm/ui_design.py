"""Linked 4bpp screens: --baseline pairs actual LCD frames, never UI mockups.
Run from the repo with PYTHONPATH=build/arm-sim:tests/arm:tools.
"""
import argparse
from pathlib import Path
from hashlib import sha256
from collections import defaultdict
from unicorn import UC_HOOK_CODE
from edition import png
from keypad import run, KEYS
from editor import replay
from desktop_panel import Desktop, Volume, listing
from python_app import PythonKeys
from surface import Surface
from fatfs import FatFs, PRIMARY, snapshot

KEYS.update(VARS=24)
SLOTS='SYMB ENTER ENTER DOWN X X2 ENTER . . DOWN X PLUS 3 ENTER . . UP F2 . .'
METERS={
    'Symb': (SLOTS,'DOWN DOWN UP UP '*4),
    'Chars': ('SH VARS','RIGHT DOWN UP LEFT '*4),
    'Lab': ('SH F5','RIGHT RIGHT DOWN LEFT LEFT UP'),
    'NUM1': ('NUM . .','DOWN '*8+'UP '*16+'DOWN '*8),
    'NUM2': ('SYMB ENTER ENTER DOWN X X2 ENTER . . NUM . .','DOWN '*8+'UP '*16+'DOWN '*8)
}

def nib(f,x,y):
    return f[128*y+x//2]>>(0 if x%2 else 4)&15

def verify(elf,baseline=False):
    for name,(start,moves) in METERS.items():
        ticks,_=replay(elf,start+' '+moves,insns=True)
        group=ticks[len(start.split()):]
        first=ticks[len(start.split())-1].frame
        assert group[-1].frame==first,(name,'return')
        if not baseline:
            if name=='Chars':
                # c0 at x=17 snaps left to 15; c1 starts aligned at 54.
                # RIGHT/LEFT touch both 37px and 35px; DOWN/UP touch c1 twice.
                assert [t.pixels for t in group]==[72*16,70*16,70*16,72*16]*4
            if name=='Symb':
                # x=4 snaps to the ST7586 3-pixel boundary at x=3.
                assert all(t.pixels==2*249*19 for t in group)
                for i,(t,focus) in enumerate(zip(group,(2,3,2,1)*4)):
                    for r in range(4):
                        y=16+20*r
                        assert nib(t.frame,4,y+2)==(1 if r==focus else 15),(i,r)
                        assert nib(t.frame,8,y+2)==(13 if r==focus else 15)
                        assert nib(t.frame,14,y+11)==(1 if r in (0,2) else 15)
                        for a,b,w,h in [(11,5,9,9),(25,7,5,5)]:
                            assert all(nib(t.frame,x,z)==nib(first,x,z)
                                       for x in range(a,a+w) for z in range(y+b,y+b+h))
                assert all(nib(first,x,125)==14 for x in range(256))
        print(name,len(group),'ARM',sum(t.work for t in group),
              'LCD',sum(t.pixels for t in group),sha256(first).hexdigest()[:16],flush=True)

    class Counter:
        def __init__(self,c):
            self.n=0
            c.u.hook_add(UC_HOOK_CODE,self.inc,begin=0x100000,end=0x4fffff)
        def inc(self,*_): self.n+=1
        def marker(self): return self.n
        def since(self,n): return self.n-n
    d=Desktop(elf,Volume({b'/':listing(40)}),counter=Counter)
    totals=defaultdict(lambda:[0,0])
    for name,k,s in [
        ('','F5 DOWN DOWN DOWN DOWN DOWN',0),
        ('Clock','.',1),('Clock','.',1),('Clock','.',1),
        ('','ENTER RIGHT',0),('Clock editing','.',1),('Minute','.',1),
        ('','HOME F4',0),('Sys','.',1),('','F2 MATH',0),
        ('Finder','DOWN',0),('Scroll','DOWN',0),('Scroll','DOWN',0),('Scroll','UP',0)
    ]:
        d.verify(k,second=s)
        _,area,ins=d.cost[-2]
        totals[name][0]+=ins
        totals[name][1]+=area
    for name,(ins,area) in totals.items():
        if name: print(name,'ARM',ins,'LCD',area)
    if not baseline: assert totals['Clock'][1]==12*12*3

def panels(elf):
    def calc(keys):
        frames=[]
        def observe(c,k,fb):
            if k is not None: frames.append(bytes(c.u.mem_read(fb,128*127)))
        vol=FatFs({PRIMARY:snapshot(19,b'M1\t[[1,2,3],[4,5,6],[7,8,9]]\n')})
        run(elf,vol,keys+' ON ON ON HOME',observe=observe)
        return frames[len(keys.split())-1]
    d=Desktop(elf,Volume({b'/':listing(31,'reverse')}))
    yield '01-Apps-Clock',[d.verify(k) for k in ('HOME','F2 DOWN','F5 SH DOWN','ENTER RIGHT')]
    yield '02-Functions',[calc(k) for k in (
        SLOTS,SLOTS+' ENTER LEFT',SLOTS+' PLOT . . MATH DOWN DOWN',SLOTS+' NUM . . UP UP')]
    yield '03-Calc-Lab',[calc(k) for k in (
        '1 SLASH 3 ENTER . . 5 X2 ENTER . . 2 PLUS 3 ENTER . . UP UP',
        'F1 RIGHT DOWN','SH 4 . . 1 . . RIGHT DOWN','SH F5 RIGHT DOWN')]
    py=PythonKeys(elf,{'/average.py':b'print(42)\n','/series.py':b'print(2+2)\n'})
    code=[py.tick(k) for k in ('DOWN','ENTER ENTER F3 RIGHT')]
    py.finish()
    v=Surface(elf)
    v.settle()
    code.extend(v.tick(k) for k in ('.','F5 RIGHT'))
    v.finish()
    yield '04-Python-3D',code

def measured_flows(elf):
    # Reuse the six established key sequences, not the performance subset
    # from METERS above. The normal model counts translated blocks. Replay
    # each once more with instruction hooks and check the same ELF's digest.
    import vrom_workflow as w
    from draft_motion import Screen
    data=w.collect(elf)
    for group,metrics in [('unseen',('first','repeat')),('diagnostic',('first','repeat')),
                          ('ui',('total',))]:
        for metric in metrics:
            totals=tuple(map(sum,zip(*(v[metric] for v in data[group].values()))))
            print(group,metric,'reads/faults/blocks',totals)
    class Meter(w.Counter):
        def __init__(self,c):
            self.instructions=0
            super().__init__(c)
            c.u.hook_add(UC_HOOK_CODE,self.inc,begin=0x100000,end=0x4fffff)
            c.u.ctl_flush_tb()
        def inc(self,*_): self.instructions+=1
        def marker(self): return (self.instructions,)
    counter=w.Counter
    total=0
    try:
        w.Counter=Meter
        for k,row in data['ui'].items():
            if k=='3d': actual=w.surface(elf)
            elif k=='python': actual=w.python_editor(elf)
            else: actual=w.desktop(elf,' '.join(key for key,_ in row['keys']))
            assert actual['result']==row['result'],k
            print(k,'instructions',actual['total'][0],'reads/faults/blocks',row['total'])
            total+=actual['total'][0]
    finally:
        w.Counter=counter
    print('UI instructions',total)

    for route in ('NUM1','NUM2'):
        start,moves=METERS[route]
        ticks,_=replay(elf,start+' '+moves+' F2 F1 SH VIEWS F6',insns=True)
        assert ticks[len(start.split())-1].frame==ticks[-5].frame==ticks[-3].frame==ticks[-1].frame
        print(route,'page round trip ARM',sum(t.work for t in ticks[-4:-2]),
              'LCD',sum(t.pixels for t in ticks[-4:-2]))
    disk={'/'+('z'*45 if i%3==2 else 'a')+str(i)+'.py':b'print(12)\n' for i in range(17)}
    py=PythonKeys(elf,disk)
    panel=Screen(py)
    count=0
    def instruction(*_):
        nonlocal count
        count+=1
    py.u.hook_add(UC_HOOK_CODE,instruction)
    py.u.ctl_flush_tb()
    panel.lcd.clear()
    for k in ('DOWN DOWN DOWN DOWN UP UP UP UP '*3).split():
        assert py.tick(k)==panel.lcd.pixels
    print('Library 24 moves ARM',count,'LCD',panel.lcd.area())
    panel.close()
    py.finish()
    return {(k,name):v['result'] for k in ('unseen','diagnostic')
            for name,v in data[k].items()}

def paired(old,new,out):
    out.mkdir(parents=True,exist_ok=True)
    for (a,before),(b,after) in zip(panels(old),panels(new)):
        assert a==b and len(before)==len(after)==4
        frames=[raw for pair in zip(before,after) for raw in pair]
        assert all(len(raw)==16256 for raw in frames)
        print(a,sha256(b''.join(frames)).hexdigest(),flush=True)
        png(out/(a+'.png'),frames,3,2)

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf',type=Path)
    parser.add_argument('--baseline',type=Path)
    mode=parser.add_mutually_exclusive_group()
    mode.add_argument('--images',type=Path)
    mode.add_argument('--flows',action='store_true',help='six UI routes plus holdouts, NUM pages and Python library')
    args=parser.parse_args()
    if args.images:
        assert args.baseline
        paired(args.baseline,args.elf,args.images)
    elif args.flows:
        reference=measured_flows(args.baseline) if args.baseline else None
        current=measured_flows(args.elf)
        if reference is not None:
            assert reference==current
            print('PASS unchanged held-out and diagnostic results',len(current))
    else:
        if args.baseline: verify(args.baseline,True)
        verify(args.elf)
