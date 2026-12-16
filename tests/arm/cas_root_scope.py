#!/usr/bin/env python3
"""Exact-root worker failure, scope and persistence probes. No real filesystem mounted in ARM."""
from pathlib import Path
from a4_test import observe_limbs,refuse
import sys,argparse,gc
from numeric import Calc,begin,take
from fatfs import FatFs,PRIMARY,ALTERNATE,snapshot
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0 as R0,UC_ARM_REG_LR as LR,UC_ARM_REG_PC as PC
A=(2**70+3)**2;B=2**32
DATA=f'M1\t[[1,2],[3,4]]\na\t{A}\nb\t{B}\nl\t[1,2,3]\nq\t19\n'.encode()
SLOT=snapshot(4,DATA)
ERR=(4,'Integer out of memory','')
def ev(c,s,d=False,deg=False):
 begin(c,s,d,deg);c.worker();return take(c)
class Gate:
 def __init__(self,elf):
  self.v=FatFs({PRIMARY:SLOT});c=self.c=Calc(elf,volume=self.v);self.live=False
  name,=(s for s in c.sym if s.startswith('_ZN4giac15hp39IntegerRoot'))
  for key,t in [('entry',name),('holder','_ZnwjRKSt9nothrow_t'),('core','hp39_sqrt_integer'),('small','hp39_sqrt_u32'),('sieve','hp39_square_candidate')]:
   pc=c.sym[t]&~1;c.u.hook_add(UC_HOOK_CODE,self.cb,key,begin=pc,end=pc)
  observe_limbs(c,self.cb,'alloc','grow')
  c.u.ctl_flush_tb()
 def cb(self,u,pc,size,key):
  if not self.live or self.hit:return
  if not self.trace and key!='entry':return
  self.trace.append(key)
  if key not in ('holder','alloc','grow'):return
  self.seq+=1
  if self.pos==self.seq:
   self.hit=True;refuse(self.c,key,'alloc','grow')
 def trigger(self,expr,dec=False,pos=0,deg=False):
  self.trace=[];self.hit=False;self.seq=0;self.pos=pos;self.live=True
  r=ev(self.c,expr,dec,deg);self.live=False
  return r
 def fail(self,expr,pos,dec=False,deg=False):
  saved=ev(self.c,'43/47')
  r=self.trigger(expr,dec,pos,deg);ans=ev(self.c,'ans')
  assert self.hit and r==ERR and ans==saved,(expr,pos,dec,r,ans,saved,self.trace)
  assert self.trace[0]=='entry' and self.trace.count('entry')==1,(expr,pos,self.trace)
 def unchanged(self):
  for s,v in [('a',A),('b',B),('q',19),('l','[1,2,3]'),('M1','[[1,2],[3,4]]')]:
   result=ev(self.c,s);assert result[:2]==(0,str(v)),(s,v,result)
def run(elf):
 n=0
 for arg,root,count in [('a',2**70+3,4),('b',2**16,2),('(2^70+3)^2',2**70+3,4),('(2^511+13)^2',2**511+13,4)]:
  z=Gate(elf);e='sqrt('+arg+')'
  assert z.trigger(e)[:2]==(0,str(root)) and z.seq==count and z.trace.count('core')==1,(arg,z.seq,z.trace)
  for action in ['q:=','q+=','a:=','l[0]+=','M1[1,0]:=']:
   for dec in (False,True):
    for pos in range(1,count+1):
     z.fail(action+e,pos,dec,bool(n%2));n+=1
     z.unchanged()
     assert ev(z.c,e)[:2]==(0,str(root))
  assert z.c.shutdown() is None and not z.v.writes and z.v.files[PRIMARY]==SLOT
  r=Calc(elf,volume=FatFs(z.v.files));assert ev(r,'q')[1]=='19' and ev(r,'a')[1]==str(A)
  del z,r;gc.collect()
 print('PASS',n,'checked result and scratch refusal positions; holder, limbs, alias, Ans, immediate recovery, closed clean snapshots and reopen',flush=True)
 z=Gate(elf)
 for dec in (False,True):
  for x in [1,3,9,127,46340]:
   result=z.trigger('sqrt('+str(x*x)+')',dec)
   assert result[:2]==(0,str(x)) and z.trace==['entry','small'],(x,dec,result,z.trace)
 print('PASS 10 small square paths without result holder or scratch allocation',flush=True)
 for dec in (False,True):
  z.fail('q:=sqrt((2^900+1)^2)',4,dec);z.unchanged()
 assert z.c.shutdown() is None and not z.v.writes
 print('PASS large reply: refusal before exact display limit, DEC or normal output',flush=True)
 z=Gate(elf)
 z.fail('q+=(l[0]:=7)+sqrt(a)',3)
 assert ev(z.c,'l')[1]=='[7,2,3]' and ev(z.c,'q')[1]=='19'
 after=DATA.replace(b'[1,2,3]',b'[7,2,3]')
 assert z.c.shutdown()==after and z.v.files[ALTERNATE]==snapshot(5,after)
 salvaged=Calc(elf,volume=FatFs(z.v.files))
 assert ev(salvaged,'q')[1]=='19' and ev(salvaged,'l')[1]=='[7,2,3]'
 print('PASS independent successful side effect before failed root retained after reboot',flush=True)
if __name__=='__main__':run(Path(sys.argv[1]))
