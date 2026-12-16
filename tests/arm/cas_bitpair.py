#!/usr/bin/env python3
"""Numeric and allocation-gate ARM tests for the checked pair adapter. Use simulated snapshots only."""
import argparse,operator,random,gc
from pathlib import Path
from a4_test import observe_limbs,refuse
from numeric import Calc,begin,take
from fatfs import FatFs,PRIMARY,ALTERNATE,snapshot
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0 as R0,UC_ARM_REG_PC as PC,UC_ARM_REG_LR as LR
A=2**60+5;B=2**64+1
DATA=f'M1\t[[1,2],[3,4]]\na\t{A}\nb\t{B}\nl\t[1,2,3]\nq\t19\n'.encode()
SLOT=snapshot(4,DATA)
ERR=(4,'Integer out of memory','')
OPS={'bitand':operator.and_,'bitor':operator.or_,'bitxor':operator.xor}
def ev(c,s,d=False):
 begin(c,s,d);c.worker();return take(c)
def ref(op,x,y):
 if abs(x)<1<<31 and abs(y)<1<<31:return OPS[op](x,y)
 f=lambda n:n if abs(n)>=1<<31 else n&0xffffffff
 u,v=f(x),f(y)
 sx=lambda n:(abs(n).bit_length()+27)//28
 w=u if sx(u)>sx(v)else v
 return (-1 if w<0 else 1)*OPS[op](abs(u),abs(v))
def oracle(elf,baseline=None):
 c=Calc(elf);old=Calc(baseline)if baseline else None
 nums=[0,1,-1,7,-7,-2**31,2**31-1,2**31,2**32-1,-(2**32+3),2**60+5,-2**60-5,2**130+17,-2**133+100]
 pairs=[(x,y)for x in nums for y in nums]
 rng=random.Random(17359)
 for i in range(84):
  n=rng.choice([31,32,33,54,55,56,57,85,127,128,129,160,200,240,270,298])
  x=2**n+rng.randrange(2**30);y=2**max(31,n+(i%9)-4)+rng.randrange(2**30)
  pairs.append((x if i&1 else -x,y if i&2 else -y))
 count=0
 for x,y in pairs:
  for op in OPS:
   expr=f'{op}({x},{y})';expected=ref(op,x,y);z=ev(c,expr)
   assert z[:2]==(0,str(expected)),(expr,z,expected)
   if old:assert z==ev(old,expr),(expr,z)
   count+=1
 print('PASS',count,'signed pair oracle results incl equal-length sign and unsigned mixed, compared:',bool(old),flush=True)
 for op in OPS:
  for n in [64,1791,1792,1793,1900,1901]:
   v1=f'2^{n}+7';v2=f'2^{n-2}+17'
   exp={'bitand':'1','bitor':f'2^{n}+2^{n-2}+23','bitxor':f'2^{n}+2^{n-2}+22'}[op]
   expr=f'hamdist({op}({v1},{v2}),{exp})';z=ev(c,expr)
   assert z[:2]==(0,'0'),(expr,z)
   if old:assert z==ev(old,expr)
 print('PASS 18 high-limb cases including realloc boundary and 1901-bit exponent',flush=True)
 if old:
  count=0
  for op in OPS:
   for arg in ('x,1','1,x','1/3,2','2.5,3','"a","b"','[1,2],[2,3]','[2^64,7],[3,5]','1,2,4','1','1+i,2'):
    e=op+'('+arg+')';a=ev(c,e);b=ev(old,e);assert a==b,(e,a,b);count+=1
  print('PASS',count,'fallback equality (symbolic, list, arity, text, complex)',flush=True)
class Gate:
 def __init__(self,elf):
  self.v=FatFs({PRIMARY:SLOT});c=self.c=Calc(elf,volume=self.v);self.live=False
  name,=(s for s in c.sym if 'L11hp39BitPair' in s and not s.startswith('___'))
  for key,t in [('pair',name),('holder','_ZnwjRKSt9nothrow_t')]:
   pc=c.sym[t]&~1;c.u.hook_add(UC_HOOK_CODE,self.cb,key,begin=pc,end=pc)
  observe_limbs(c,self.cb,'digits','grow')
  c.u.ctl_flush_tb()
 def cb(self,u,pc,size,key):
  if not self.live or self.hit:return
  if not self.trace and key!='pair':return
  self.trace.append(key)
  if self.goal==key:
   self.hit=True;refuse(self.c,key,'digits','grow')
 def fail(self,expr,where,dec=False):
  saved=ev(self.c,'43/47')
  self.trace=[];self.goal=where;self.hit=False;self.live=True
  r=ev(self.c,expr,dec);self.live=False
  ans=ev(self.c,'ans')
  assert self.hit and r==ERR and ans==saved,(expr,where,dec,r,ans,self.trace)
  assert self.trace==['pair','holder','digits','grow'][:self.trace.index(where)+1],(where,self.trace)
 def unchanged(self):
  for s,v in [('a',A),('b',B),('q',19),('l','[1,2,3]'),('M1','[[1,2],[3,4]]')]:
   assert ev(self.c,s)[:2]==(0,str(v)),s
def faults(elf):
 n=0
 for op in OPS:
  z=Gate(elf)
  for arg in ['a,b','b,a','a,a','7,b','b,-1','2^1901+7,2^1857+17']:
   e=f'{op}({arg})'
   for action in ['q:=','q+=','l[0]+=','M1[1,0]:=']:
    for tag in (['holder','digits','grow'] if '1901' in arg else ['holder','digits']):
     z.fail(action+e,tag,bool(n%2));z.unchanged();n+=1
     assert ev(z.c,op+'(a,b)')[:2]==(0,str(ref(op,A,B)))
  assert z.c.shutdown() is None and not z.v.writes and z.v.files[PRIMARY]==SLOT
  r=Calc(elf,volume=FatFs(z.v.files));assert ev(r,'q')[1]=='19';gc.collect()
 print('PASS',n,'injected holder/digit/growth failures, no partial stores, clean snapshots, immediate recovery',flush=True)
 z=Gate(elf)
 z.fail('q+=(l[0]:=7)+bitand(a,b)','digits')
 assert ev(z.c,'l')[1]=='[7,2,3]'and ev(z.c,'q')[1]=='19'
 after=DATA.replace(b'[1,2,3]',b'[7,2,3]')
 assert z.c.shutdown()==after and z.v.files[ALTERNATE]==snapshot(5,after)
 print('PASS retain preceding successful store on later refusal',flush=True)
if __name__=='__main__':
 a=argparse.ArgumentParser();a.add_argument('elf',type=Path);a.add_argument('--baseline',type=Path);a.add_argument('--only',choices=['fail','math']);p=a.parse_args()
 if p.only!='math':faults(p.elf)
 if p.only!='fail':oracle(p.elf,p.baseline)
