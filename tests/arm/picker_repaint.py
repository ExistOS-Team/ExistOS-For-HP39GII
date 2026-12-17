"""Verify committed partial LCD frames vs same-key forced redraws."""
from pathlib import Path
import sys,hashlib
from keypad import run
from fatfs import FatFs
from editor import replay
def verify(path):
    seq='F5 '+'DOWN '*8+'UP '*8+'F6 MATH '+'DOWN '*12+'UP '*12+'F4 DOWN UP SH F4 SH DOWN UP SH UP RIGHT DOWN X BS F3 LEFT F6'
    normal,history=replay(path,seq,True)
    assert not history
    frames=[]
    def refresh(c,key,fb):
        if key is not None:
            frames.append(bytes(c.u.mem_read(fb,128*127)))
        c.u.mem_write(c.sym['UIForceRefresh'],b'\1')
    run(path,FatFs(),seq+' HOME',settings=True,observe=refresh)
    assert len(normal)==len(frames)
    for i,(t,f) in enumerate(zip(normal,frames)):
        if t.frame!=f:
            diff=[(k//128,k%128,a,b) for k,(a,b) in enumerate(zip(t.frame,f)) if a!=b]
            raise AssertionError((i,t.key,len(diff),diff[:8]))
    print('PASS forced vs transferred',len(frames),hashlib.sha256(b''.join(frames)).hexdigest())
if __name__=='__main__': verify(Path(sys.argv[1]))
