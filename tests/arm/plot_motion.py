"""Held pan/zoom preview. Compare the released LCD and all ordinary actions
to full 256-column resampling on the previous ELF, including clock rollover.
"""
from pathlib import Path
import argparse, hashlib
from keypad import KEYS, run
from fatfs import FatFs
from unicorn import UC_HOOK_CODE

def script(elf, sequence, factory, taps=False):
    held = None
    ms = 0xfffffe70
    def schedule(key):
        nonlocal held, ms
        dt = {'+':259, '@':1, '*':45, '~':1, '-':50}.get(key, 5)
        ms = (ms+dt)&0xffffffff
        ev = None
        if key.startswith('!'):
            held=KEYS[key[1:]]
            ev=0x10000|held
        elif taps and key in ('@','*'):
            # Matched contemporary ELF: a fresh key per step is the
            # exact 256-column reference even with previews compiled in.
            ev=0x10000|held
        elif key in ('-', '~'):
            assert held is not None
            if key=='~': ev=held
            held=None
        elif key not in ('+', '@', '*', '.'):
            held=None
            ev=0x10000|KEYS[key]
        return ev,ms,held
    t = calls = 0
    timer = None
    rows = []
    def observe(c,key,fb):
        nonlocal t, timer, calls
        if key is None:
            timer=factory(c.u) if factory else None
            def hit(*_):
                nonlocal calls
                calls+=1
            addresses=[v&~1 for k,v in c.sym.items() if k.startswith('_ZNK10CalcEngine12evalPlotFast')]
            assert len(addresses)==1,addresses
            c.u.hook_add(UC_HOOK_CODE,hit,begin=addresses[0],end=addresses[0])
            return
        frame=bytes(c.u.mem_read(fb,128*127))
        now=timer.read() if timer else 0
        dig=lambda b:hashlib.sha256(b).hexdigest()
        rows.append((key,dig(frame),dig(frame[:14*128]+frame[112*128:]),now-t,calls))
        calls=0
        t=now
    v=FatFs()
    run(elf,v,sequence+' HOME',observe=observe,physical=schedule)
    assert not v.writes and [r[0]for r in rows]==sequence.split()
    return rows

def compare(elf,baseline,factory=None,taps=False):
    sweeps=[
        ('sin','PLOT . . F1', 'RIGHT', 16, '~', '. F1 RIGHT NUM DOWN UP'),
        ('two','SYMB ENTER ENTER DOWN COS X ENTER . . PLOT . . F1', 'LEFT', 15, '-', '. F1 DOWN 5 RIGHT 5'),
        ('pole','1 SLASH X PLOT . . F1','RIGHT',8,'F1','RIGHT 6 0 ENTER'),
        ('zoom','SIN X PLUS COS X PLOT . .','PLUS',10,'~','. NUM DOWN'),
        ('out','X X2 PLOT . .', 'MINUS',7,'NUM','UP DOWN'),
        ('cross','PLOT . . 5','PLUS',6,'-','. 5 RIGHT'),
        ('table','X X2 PLOT . . F1', 'LEFT',6,'NUM','DOWN UP'),
        ('trace','PLOT . .', 'RIGHT',6,'~','. LEFT NUM'),
        ('vertical','PLOT . . F1','UP',6,'-','. F1 RIGHT')]
    report={}
    for name,setup,key,n,end,tail in sweeps:
        seq=setup+' !'+key+' + @'+' *'*(n-1)+' '+end+' '+tail
        a=script(baseline,seq,factory,taps);b=script(elf,seq,factory)
        preview=name not in ('trace','vertical','cross')
        changes=0; costs=[];snapshots=[];release=0
        for i,(x,y) in enumerate(zip(a,b)):
            k=x[0]
            if k in ('@','*') and preview:
                assert x[2]==y[2],(name,'header or legend',i,k)
                assert x[4]>=1 and y[4]==0,(name,'work',i,x,y)
                changes+=x[1]!=y[1]
                costs.append([x[3],y[3]])
            else:
                assert x[1]==y[1],(name,'frame',i,k,x,y)
                if not preview:assert x[4]==y[4]
                if i and a[i-1][0]=='*'and preview:
                    assert y[4]>=1,(name,'no settle',i,y)
                    release=y[3]-x[3]
            snapshots.append(y[1])
        assert changes==(n if preview else 0),(name,n,changes)
        report[name]=dict(preview=preview,count=n,keys=seq,held=costs,release=release,frames=snapshots)
        print('PASS',name,len(snapshots),changes,list(map(sum,zip(*costs))),release,flush=True)
    return report

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--baseline',type=Path,required=True)
    p.add_argument('--taps',action='store_true',help='baseline also supports previews; compare independent presses')
    args=p.parse_args()
    compare(args.elf,args.baseline,taps=args.taps)
