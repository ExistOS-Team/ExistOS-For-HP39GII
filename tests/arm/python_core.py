#!/usr/bin/env python3
"""Compare arithmetic dispatch, scopes and exceptions to a prior HP39 ELF."""
from pathlib import Path
import argparse
import python_parse as py
import random
from collections import Counter

def extended():
    # Includes small-int limits, overflow, big-int, booleans, subclasses
    # and in-place mutation. No changes to the guest or the error path.
    values = [-1073741825, -1073741824, -1073741823, -65536, -32769, -1, 0, 1,
              32767, 32768, 65535, 1073741822, 1073741823, 1073741824, 2**47]
    for op in ['+', '-', '*', '==', '!=', '<', '>', '<=', '>=', '%', '//', '&', '|', '^']:
        for i, a in enumerate(values):
            subset = [b for b in values if b or op not in ('%', '//')]
            body = 'def f(x,y):\n return x '+op+' y\nx='+str(a)+'\n'
            text = body+'for y in '+repr(subset)+':\n print(f(x,y))\n'
            yield text
        if op in ('+', '-', '*'):
            yield 'def f(x,y):\n x'+op+'=y\n return x\nfor x in '+repr(values)+':\n for y in [-1,0,1,32768]:print(f(x,y))\n'
    yield 'x=100\ndef a(x):\n y=x+1\n def b():\n  global x\n  x+=y\n b()\na(12)\nprint(x)\n'
    yield 'x=91\nclass C:\n x=17\n y=x+2\nx=C()\nx.x=23\nprint(x.x,x.y)\ndel x.x\nprint(x.x)\n'
    yield 'class C:\n def __add__(self,v):return 77\n def __lt__(self,v):return True\na=C()\nprint(a+2,a<2)\n'
    yield 'class C:\n def __getattr__(self,x):return 31\na=C()\nprint(a.x)\n'
    yield 'class C:\n def f(self):return 42\nc=C()\nprint(c.f())\nc.f=7\nprint(c.f)\ndel c.f\nprint(c.f())\n'
    yield 'a=True\nb=False\nprint(a+b,a-b,a*b,0==b,a==1)\n'
    yield 'print(3**1000>4)\n'
    for k in (5, 16, 17, 31, 33, 69, 123):
        create=''.join('n%d=%d\n'%(x,x)for x in range(k))
        delete=''.join('del n%d\n'%x for x in range(0,k,3))
        reinit=''.join('n%d=%d\n'%(x,-x-7)for x in reversed(range(0,k,3)))
        yield create+delete+reinit+'print(n0,n1,n3,n%d)\n'%(k-1)
    r=random.Random(0x123701)
    for i in range(30):
        base=r.choice(('x','(x+1)','(x**2-7)','(3*x+1)','(-x)','(x-2)'))
        for j in range(r.randrange(1,5)):
            base='('+base+r.choice(('+','-','*'))+str(r.randrange(1,3456))+')'
        expr='for x in range(-3,8):\n print('+base+')\n'
        yield expr
        yield expr[:r.randrange(5,len(expr))]
def run(elf,base):
    a,b=py.Port(elf),py.Port(base)
    py.guards(a)
    for mem in (16384,24576):
        cnt=Counter()
        for i,text in enumerate(extended()):
            ans,old=a.execute(text,mem),b.execute(text,mem)
            assert ans==old,(i,repr(text)[:90],ans,old)
            cnt['exception' if old[0] else 'success']+=1
        assert i+1==287 and cnt==dict(exception=29,success=258)
        print('MATCH EXTENDED',mem,i+1,dict(cnt),flush=True)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--baseline',type=Path,required=True)
    a=p.parse_args()
    run(a.elf,a.baseline)

