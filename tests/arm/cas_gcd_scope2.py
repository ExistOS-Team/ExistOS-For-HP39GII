#!/usr/bin/env python3
"""ARM simulation: numeric error propagation through direct and nested Giac assignments."""
import argparse,math
from pathlib import Path
from a4_test import observe_limbs,refuse
from numeric import Calc,begin,take
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0 as R0,UC_ARM_REG_R1 as R1,UC_ARM_REG_R2 as R2,UC_ARM_REG_LR as LR,UC_ARM_REG_PC as PC
ERR=(4,'Integer out of memory','')
A='2^1901+7';B='3^41+17';E='gcd('+A+','+B+')';F='('+A+')/('+B+')'
def ask(c,s):
 begin(c,s,False);c.worker();return take(c)
class Fault:
 def __init__(self,path):
  c=self.c=Calc(path);self.live=False
  self.attach(c)
 def attach(self,c):
  for key,name in [('start','_ZN4giac3gcdERKNS_3genES2_PKNS_7contextE'),('obj','_ZnwjRKSt9nothrow_t'),('mp','mp_gcd')]:
   pc=c.sym[name]&~1;c.u.hook_add(UC_HOOK_CODE,self.visit,key,begin=pc,end=pc)
  observe_limbs(c,self.visit,'calloc','realloc')
  c.u.ctl_flush_tb()
 def visit(self,u,pc,size,key):
  if not self.live or self.hit:return
  if key=='start':
   if all((self.c.read32(u.reg_read(r))&31)==2 for r in (R1,R2)):self.stage='g'
   return
  if key=='obj':
   if self.stage!='g':return
   self.stage='new';label='holder'
  elif key=='mp':self.stage='mp';return
  elif key in ('calloc','realloc'):
   if self.stage=='new' and key=='calloc':label='digits';self.stage='ready'
   elif self.stage=='mp':label='mp'+str(1+sum(s.startswith('mp') for s in self.trace))
   else:return
  else:return
  self.trace.append(label)
  if label==self.goal:
   self.hit=True;refuse(self.c,key,'calloc','realloc')
 def fire(self,expr,goal,old=False):
  c=self.c
  assert ask(c,'q:=19')[:2]==(0,'19') and ask(c,'r:=23')[:2]==(0,'23')
  saved=ask(c,'43/47');assert saved[1]=='43/47'
  self.trace=[];self.goal=goal;self.stage='';self.hit=False;self.live=True
  y=ask(c,expr);self.live=False
  if goal is None:return y,self.trace
  assert self.hit,(expr,goal,self.trace,y)
  z=ask(c,'ans');q=ask(c,'q');r=ask(c,'r')
  if old:
   assert (y[0]==0 and y[1]=='0' and q[1]=='0' and z[1]=='0') if expr=='q:='+E else (y[0]==4 and q[0]==4),(y,z,q,r)
  else:
   assert y==ERR and z==saved and q[1]=='19' and r[1]=='23',(expr,goal,self.trace,y,z,q,r)
   assert ask(c,E)[:2]==(0,'13') and ask(c,'ans+29')[:2]==(0,'42')
  return y,z,q,r
def check(path,prior=None):
 if prior:
  old=Fault(prior)
  for expr in ('q:='+E,'q:='+F):
   for pos in ['mp1','mp2']:old.fire(expr,pos,True)
  print('PASS baseline witness gcd returned false zero; fraction clobbered q',flush=True)
 p=Fault(path);n=0
 cases=['q:='+E,'q:='+F,'q:=1+'+E,'q:=[1,'+E+']','[q,r]:=['+E+',4]','q:=gcd(2^1024-1,2^768-1)',
        'q:=gcd(3*(2^1100-1),5*(2^1100-1))','q:=gcd(3*2^900,5*2^960)','q:=ifactor(32416187567*65537)']
 for expr in cases:
  out,tr=p.fire(expr,None)
  assert out[0] in (0,5) and 'mp1' in tr,(expr,out,tr)
  print('route',expr,tr[:9],out[0],flush=True)
  if expr=='q:='+E:assert tr[:5]==['holder','digits','mp1','mp2','mp3'],tr
  # Restrict to allocations in GCD itself, not subsequent formatting.
  pos=['mp1','mp2'] if 'ifactor' in expr else ['mp1','mp2','mp3']
  if '1100' in expr or '900' in expr:pos.extend(['mp4','mp5'])
  for label in [x for x in ['holder','digits']if x in tr]+pos:p.fire(expr,label);n+=1
 print('PASS scoped memory refusal and recovery',n,'including assignment, list, fraction, unpack and Ans',flush=True)
def mixed(path):
 c=Calc(path);calls=[]
 def cb(u,a,b,k):calls.append(k)
 for k in ['hp39_gcd_word','mp_mod']:
  pc=c.sym[k]&~1;c.u.hook_add(UC_HOOK_CODE,cb,k,begin=pc,end=pc)
 c.u.ctl_flush_tb()
 powers=[(n,k)for n in (32,57,93,127,387,789,1024,1795)for k in (1,3,65537,268435453,268435456,1073741824,2147483646,2147483647)]
 cases=[]
 for j,(n,k) in enumerate(powers):
  a=(1<<n)+(j%7)*2
  for sign in (-1,1):
   expr=('(-'if j&1 else '(')+'2^'+str(n)+('-' if j&1 else '+')+str((j%7)*2)+')'
   args=[expr,str(sign*k)]
   if sign<0:args.reverse()
   cases.append(('gcd('+','.join(args)+')',math.gcd(a,k)))
 cases.extend([('gcd(-2147483648,2^100)',1<<31),('gcd(2^100,-2147483648)',1<<31)])
 for s,expect in cases:
  y=ask(c,s);assert y[:2]==(0,str(expect)),(s,y,expect)
 assert calls.count('hp39_gcd_word')>=100,calls[:10]
 print('PASS',len(cases),'mixed-word expressions, routes',calls.count('hp39_gcd_word'),'mod calls',calls.count('mp_mod'),flush=True)
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('--baseline',type=Path)
 a=p.parse_args();check(a.elf,a.baseline);mixed(a.elf)
