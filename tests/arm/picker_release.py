"""ARM MATH and Menu scroll replay. Compare same catalog without paint reuse."""
import sys,hashlib
from pathlib import Path
from editor import replay

def rows(p):
    groups=[
        ('start','.'),
        ('menu','F5 '+'DOWN '*8+'UP '*8+'F6'),
        ('open','MATH'),
        ('list','DOWN '*4+'UP '*4),
        ('scroll','DOWN '*19+'UP '*19),
        ('filter','F4 DOWN UP SH F4 SH DOWN UP SH UP RIGHT DOWN X BS F3 LEFT F6')]
    ticks,h=replay(p,' '.join(s for _,s in groups),True,insns=True)
    assert not h
    i=0
    for name,s in groups:
        j=i+len(s.split())
        print(name,sum(t.work for t in ticks[i:j]),sum(t.pixels for t in ticks[i:j]),flush=True)
        i=j
    assert i==len(ticks)
    fs=[t.frame for t in ticks]
    assert fs[19]==fs[27]==fs[65]
    return fs

if __name__=='__main__':
    candidate=rows(Path(sys.argv[1]))
    if len(sys.argv)>2:
        reference=rows(Path(sys.argv[2]))
        assert len(reference)==len(candidate)
        for i,(a,b) in enumerate(zip(reference,candidate)):
            if a!=b:
                diff=[(k//128,k%128,a[k],b[k]) for k in range(len(a)) if a[k]!=b[k]]
                raise AssertionError((i,len(diff),diff[:6]))
    print('PASS',len(candidate),hashlib.sha256(b''.join(candidate)).hexdigest())
