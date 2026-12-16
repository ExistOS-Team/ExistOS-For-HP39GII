"""ARM MicroPython from worker dispatch to the first completed UI repaint.

Each script uses a fresh desktop and empty pager after DOWN F5; rerun with
F5 in the same machine, preserving cache residency but excluding the key's
own work from each interval. Instructions are Unicorn code hooks, not cycles.
PYTHONPATH=tests/arm:build/arm-sim python3 -B tools/python_workloads.py sys.elf
"""
from pathlib import Path
import argparse
import hashlib
import json
from unicorn import UC_HOOK_CODE,UC_HOOK_BLOCK,UC_HOOK_MEM_READ
from python_app import PythonKeys
from vrom import Pager
CASES = {
   'tiny':('print(7*6)\n',b'42'),
   'sum500':('s=0\nfor i in range(500): s+=i\nprint(s)\n',b'124750'),
   'sum_local':('def accumulate(n):\n s=0\n for i in range(n):\n  s+=i\n return s\nprint(accumulate(500))\n',b'124750'),
   'attribute':('class C:\n pass\nx=C()\nx.value=7\ns=0\nfor i in range(400):\n s+=x.value\nprint(s)\n',b'2800'),
   'fallback':('class C:\n value=19\n def a(self):\n  return self.value\nx=C()\ns=0\nfor i in range(96):\n s+=x.a()\nprint(s)\n',b'1824'),
   'list':('a=[i*i for i in range(128)]\ns=0\nfor i in range(128):\n s+=a[i]\nprint(s)\n',str(sum(i*i for i in range(128))).encode()),
   'float':('s=0.0\nfor i in range(240):\n s+=(i+1)*0.25\nprint(s)\n',b'7230.0'),
   'bignum':('a,b=0,1\nfor i in range(160):\n a,b=b,a+b\nprint(a)\n',b'1226132595394188293000174702095995'),
   'collect':('import gc\ns=0\nfor i in range(18):\n a=list(range(90))\n s+=len(a)\n gc.collect()\nprint(s)\n',b'1620'),
   'exception':('s=0\nfor i in range(48):\n try:\n  1/0\n except ZeroDivisionError:\n  s+=1\nprint(s)\n',b'48'),
   'trig':('import math\ns=0.0\nfor i in range(64):\n s+=math.sin(i*0.2)\nprint(int(s*1e4))\n',b'196'),
   'search':('def f(x):\n return x*x-2\nl=0.0\nh=2.0\nfor i in range(36):\n m=(l+h)*0.5\n if f(m)>0:\n  h=m\n else:\n  l=m\nprint(int(m*1e6))\n',b'1414213'),
}
TRAINING = ('tiny', 'sum500', 'attribute', 'trig')
EXTRA = {
    'linfit': ('sx=sy=sxx=sxy=0\nfor x in range(-8,9):\n y=3*x+4\n'
               ' sx+=x\n sy+=y\n sxx+=x*x\n sxy+=x*y\n'
               'a=(17*sxy-sx*sy)/(17*sxx-sx*sx)\n'
               'print(int(a),int((sy-a*sx)/17))\n', b'3 4'),
    'newton': ('x=2.0\nfor i in range(6):\n x-=(x*x*x-2*x-5)/(3*x*x-2)\n'
               'print(int(x*1e6))\n', b'2094551'),
    'simpson': ('s=1.0\nfor i in range(1,64):\n x=i/64\n'
                ' s+=(4 if i%2 else 2)*x*x\nprint(int(1e7*s/192))\n', b'3333333'),
    'eliminate': ('m=[[2,1,5],[1,-1,1]]\nfor i in range(2):\n q=m[i][i]\n'
                  ' for j in range(3): m[i][j]/=q\n k=1-i\n r=m[k][i]\n'
                  ' for j in range(3): m[k][j]-=r*m[i][j]\n'
                  'print(int(m[0][2]),int(m[1][2]))\n', b'2 1'),
    'gcd': ('def gcd(a,b):\n while b:\n  a,b=b,a%b\n return a\n'
            'print(gcd(123456,654321))\n', b'3'),
    'recurse': ('def fib(n):\n if n<2:return n\n return fib(n-1)+fib(n-2)\n'
                'print(fib(10))\n', b'55'),
    'frequency': ('d={}\nfor x in "abracadabra":\n'
                  ' if x not in d:d[x]=0\n d[x]+=1\nprint(d["a"],d["r"])\n', b'5 2'),
    'primes': ('n=0\nfor x in range(2,101):\n d=2\n while d*d<=x:\n'
               '  if x%d==0:break\n  d+=1\n else:\n  n+=1\nprint(n)\n', b'25'),
}
ALL = {**CASES, **EXTRA}


def measure(path,name,cycles=2):
    source,expect=ALL[name]
    app=PythonKeys(path,{'/a.py':source.encode()})
    app.tick('DOWN F5')
    pager=Pager()
    count=check=dispatch=0
    def code(u,pc,size,data):
        nonlocal count
        count+=1
    def checkpoint(u,pc,size,data):
        nonlocal check
        check+=1
    def bytecode(u,pc,size,data):
        nonlocal dispatch
        dispatch+=1
    u=app.u
    u.hook_add(UC_HOOK_CODE,code)
    for sym,call in [('hp39_mpy_checkpoint',checkpoint),('mp_execute_bytecode',bytecode)]:
        addr=app.c.sym[sym]&~1
        u.hook_add(UC_HOOK_CODE,call,begin=addr,end=addr)
    u.hook_add(UC_HOOK_BLOCK,pager.span,begin=0x100000,end=0x4fffff)
    u.hook_add(UC_HOOK_MEM_READ,pager.read,begin=0x100000,end=0x4fffff)
    u.ctl_flush_tb()
    rows=[]
    for i in range(cycles):
        if i:app.tick('F5')
        old_count,old_check,old_dispatch=count,check,dispatch
        reads,faults=pager.reads,pager.faults
        out=app.execute()
        assert out==expect,(path,name,out,expect)
        delta=dict(instructions=count-old_count,polls=check-old_check,dispatch=dispatch-old_dispatch,
                   reads=pager.reads-reads,faults=pager.faults-faults,
                   result=out.decode(),frame=hashlib.sha256(app.frames[-1]).hexdigest(),
                   stack=app.worker_used)
        rows.append(delta)
        assert delta['polls']>0 and delta['dispatch']>0
    app.finish()
    return rows


if __name__=='__main__':
    ap=argparse.ArgumentParser()
    ap.add_argument('path',type=Path)
    ap.add_argument('cases',nargs='*')
    ap.add_argument('--cycles',type=int,default=2)
    ap.add_argument('--json',type=Path)
    args=ap.parse_args()
    output={}
    for name in args.cases or ALL:
        values=measure(args.path,name,args.cycles)
        output[name]=values
        print(name,[(r['instructions'], r['polls'], r['reads'], r['stack']) for r in values],flush=True)
    if args.json:
        args.json.write_text(json.dumps(output,indent=2))
