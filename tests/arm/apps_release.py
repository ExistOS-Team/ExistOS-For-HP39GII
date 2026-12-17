"""Matched real-key ARM replay for 3D and Student intervals."""
import argparse
import ast
import math
from unicorn import UC_HOOK_CODE
from phase2 import STATS, BACK
from fatfs import FatFs, PRIMARY, snapshot
from keypad import run
from surface import Surface
from vrom_workflow import Counter

def meter(c):
    counts=[0]
    def hit(*_): counts[0]+=1
    c.u.hook_add(UC_HOOK_CODE,hit)
    pages=Counter(c)
    return lambda: (counts[0], *pages.marker())

def student_fraction(df,t):
    # Substitution t=sqrt(df)*tan(theta) in Student density,
    # followed by cosine-power integration by parts.
    z=t/math.hypot(t, math.sqrt(df))
    n=df-1
    val=math.atan(t/math.sqrt(df)) if n%2==0 else z
    den=math.pi/2 if n%2==0 else 1.
    for m in range(2+n%2,n+1,2):
        val=(z*(1-z*z)**((m-1)/2)+(m-1)*val)/m
        den*=(m-1)/m
    return val/den

def intervals(elf,n):
    raw = ('L1\t'+str(list(range(1,n+1))).replace(' ','')+'\n').encode()
    vol=FatFs({PRIMARY:snapshot(19,raw)})
    m=None
    records=[]
    def watch(c,k,fb):
        nonlocal m
        if k is None: m=meter(c)
        else: records.append((k,m(),bytes(c.u.mem_read(fb,128*127))))
    keys='SH F5 1 ENTER F5 F6'
    run(elf,vol,STATS+keys+BACK+' HOME',observe=watch)
    hist=vol.files['/calc_history.txt'][25:].splitlines()
    assert len(hist)==1 and vol.writes==1
    vals=ast.literal_eval(hist[0].decode().split('\t')[1])
    center=(n+1)/2
    se=math.sqrt((n+1)/12)
    a,b=vals
    assert math.isclose(a+b,2*center,abs_tol=1e-10),vals
    assert math.isclose(student_fraction(n-1,(b-center)/se),.95,abs_tol=5e-10),vals
    i=next(i for i,r in enumerate(records) if r[0]=='ENTER')
    return vals,[x-y for x,y in zip(records[i][1],records[i-1][1])],records[i][2]

def mesh(elf):
    s=Surface(elf,direct=True)
    m=meter(s.c)
    frame=s.settle()
    first=m()
    costs=[first]
    frames=[frame]
    for expr in ('X X2 PLUS F2 X2','1 SLASH LP X MINUS DOT 2 RP','F3 1 MINUS X X2 MINUS F2 X2 RP'):
        prior=m()
        s.tick('F1 '+expr+' ENTER')
        frames.append(s.settle(24))
        costs.append(tuple(a-b for a,b in zip(m(),prior)))
    stack=s.finish()
    return frames,costs,stack

if __name__=='__main__':
    a=argparse.ArgumentParser()
    a.add_argument('baseline')
    a.add_argument('candidate')
    a.add_argument('--all',action='store_true',help='verify all 23 sample sizes')
    args=a.parse_args()
    b,c=args.baseline,args.candidate
    for n in (range(2,25) if args.all else (2,3,8,12,24)):
        old=intervals(b,n)
        new=intervals(c,n)
        assert all(math.isclose(x,y,rel_tol=1e-12,abs_tol=1e-12) for x,y in zip(old[0],new[0])) and old[2]==new[2],(n,old[0],new[0])
        print('t-test',n,old[1],new[1],flush=True)
    old,new=map(mesh,(b,c))
    assert old[0]==new[0], '3D framebuffer changed'
    print('mesh instructions/reads/faults/blocks and stack',old[1:],new[1:])
