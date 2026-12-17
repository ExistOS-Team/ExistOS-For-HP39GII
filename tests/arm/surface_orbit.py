"""Held 3D orbit: preview only during repeats. Releasing, changing mode or
dropping the key line must restore the exact pre-feature frame for that angle.
Usage: surface_orbit.py NEW_ELF --baseline PRIOR_ELF
"""
import argparse
from pathlib import Path
from hashlib import sha256
from surface import Surface, graph, KEYS

def verify(path,baseline,meter=None,taps=False,theme=False):
    old=Surface(baseline,direct=True)
    new=Surface(path,direct=True)
    counts=[meter(s.u) for s in (old,new)]if meter else []
    assert old.request==new.request and old.request<=6144
    def body(frame):
        return frame[14*128:112*128] if theme else frame
    assert body(new.settle())==body(old.settle())
    assert old.calls==new.calls==50 and old.rows==new.rows==25
    frames=[];held=[];cost=[];released=[];labels=[]
    def both(keys):
        a=old.tick(keys);b=new.tick(keys)
        assert body(a)==body(b),(keys,len(frames))
        frames.append(sha256(a).hexdigest())
        return a
    def measure(i,cmd,time=0):
        who=(old,new)[i]
        t=counts[i].read()if counts else 0
        pic=who.tick(cmd,advance_ms=time)
        return pic,(counts[i].read()-t if counts else 0)
    def drag(key,steps,fast,release,extra='',wrap=False,trace=False):
        before=(old.calls,old.rows,new.calls,new.rows)
        if wrap:old.ms=new.ms=0xffffff64
        old.held=new.held=KEYS[key]
        first=both(key)
        first_new=bytes(new.u.mem_read(new.fb,128*127))
        new.transfers.clear()
        assert old.tick(advance_ms=259)==first and new.tick(advance_ms=259)==first_new and not new.transfers
        for j in range(steps):
            # Fresh presses use the full mesh on contemporary firmware.
            a,ta=measure(0,key if taps else '.',1 if not j else 75)
            b,tb=measure(1,'.',1 if not j else 75)
            if fast:
                assert graph(a)!=graph(b),(key,j,extra,'expected preview')
                assert (first_new if theme else a)[:14*128]==b[:14*128]
                assert (first_new if theme else a)[112*128:]==b[112*128:]
                cost.append((ta,tb))
                held.append(sha256(b).hexdigest())
            else:assert body(a)==body(b),(key,j,'blocked gesture must remain exact')
        if trace:assert old.calls==new.calls and old.calls>before[0] and old.rows==new.rows==before[1]
        else:assert before==(old.calls,old.rows,new.calls,new.rows)
        new.transfers.clear()
        if release=='fifo':
            a,_=measure(0,'~'+key)
            b,t=measure(1,'~'+key)
            old.held=new.held=None
        elif release=='level':
            old.held=new.held=None
            a,_=measure(0,'.',100)
            b,t=measure(1,'.',100)
        elif release=='wake':
            a=old.force();b=new.force();old.held=new.held=None
            t=0
        else:
            assert release=='mode'
            a=old.tick(extra);b,t=measure(1,extra)
            old.held=new.held=None
        if theme and extra=='F1':
            # Editing intentionally changes the field paper and ink. Both
            # releases must exactly match independent repaints in their theme.
            assert a==old.force() and b==new.force()
        else:
            assert body(a)==body(b),(key,steps,fast,release,extra,'final frame')
        if release in ('fifo','level'):
            assert len(new.transfers)==int(fast),(key,fast,new.transfers)
            if fast:released.append(t)
        new.transfers.clear()
        assert old.tick(advance_ms=1100)==a and new.tick(advance_ms=1100)==b and not new.transfers
        frames.append(sha256(a).hexdigest())
        labels.append([key,steps,release,extra,fast])
    drag('RIGHT',24,True,'fifo',wrap=True)
    drag('LEFT',24,True,'level')
    both('F3')
    drag('RIGHT',24,True,'fifo')
    both('PLUS PLUS PLUS PLUS')
    drag('LEFT',24,True,'level')
    both('BS F3')
    drag('RIGHT',3,True,'wake')
    drag('RIGHT',2,True,'mode','F5')
    both('LEFT UP F5')
    drag('LEFT',3,True,'mode','PLOT')
    both('F6')
    drag('RIGHT',1,True,'mode','SH')
    both('SH')
    drag('LEFT',1,True,'mode','F1')
    both('F6')
    # sin(x)cos(y) -> x²-y² -> radial cos -> clipped sphere with holes.
    for _ in range(3):
        both('F2')
        assert body(new.settle())==body(old.settle())
    drag('RIGHT',7,False,'fifo')
    drag('LEFT',4,False,'level')
    before=(old.calls,new.calls)
    both('F5')
    drag('RIGHT',3,False,'level',trace=True)
    both('F5')
    assert old.calls==new.calls and old.calls>before[0]
    a=old.finish()
    b=new.finish()
    assert len(held)==106 and len(cost)==len(held)
    return dict(frames=frames,preview=held,gestures=labels,heap=new.request,stack=[a,b],
                repeat=cost,release=released)
if __name__=='__main__':
    ap=argparse.ArgumentParser()
    ap.add_argument('elf',type=Path)
    ap.add_argument('--baseline',type=Path,required=True)
    ap.add_argument('--taps',action='store_true',help='baseline also supports previews; compare independent presses')
    ap.add_argument('--theme',action='store_true',help='compare differently styled chrome; keep graph and readout exact')
    x=ap.parse_args()
    o=verify(x.elf,x.baseline,taps=x.taps,theme=x.theme)
    print('PASS orbit',len(o['gestures']),'gestures',len(o['preview']),'coarse frames, exact release',len(o['frames']),'heap',o['heap'],'stack',o['stack'])
