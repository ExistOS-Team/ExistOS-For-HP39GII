#!/usr/bin/env python3
"""Standalone ARM Calc regression for complete Gamma/Beta/Psi, not incomplete functions."""
import argparse,math
from fractions import Fraction as Q
from numeric import Calc,begin,take
from fd import session,FatFs,H,snapshot,DEC
from unicorn import UC_HOOK_CODE
from a4_test import has_leases,busy_slots
from unicorn.arm_const import UC_ARM_REG_R0,UC_ARM_REG_R1,UC_ARM_REG_LR,UC_ARM_REG_PC
EXACT='Gamma/Beta exact size limit'
RANGE='Gamma/Beta/Psi range'
COMB='Combination limit exceeded'
LONG='Result too long - use ans'
def run(c,e,d=False,g=False):
 begin(c,e,d,g);c.worker();return take(c)
def value(c,e,v):
 r=run(c,e);assert r[:2]==(0,str(v)),(e,v,r)
def integer(c,e,x):
 r=run(c,e)
 if not r[0]:
  assert r[1]==str(x),(e,r,x)
  return 0
 assert r[:2]==(5,LONG),(e,r,x)
 assert run(c,'q:=ans')[0]==5
 value(c,'sign(q)',1 if x>0 else -1)
 for p in range(0,abs(x).bit_length(),420):
  t=f'iquo(abs(q),2^{p})'if p else'abs(q)'
  w=abs(x)>>p
  if w>>420:t=f'irem({t},2^420)';w&=(1<<420)-1
  value(c,t,w)
 return 1
def full(c,e,v,scale=''):
 r=run(c,e)
 assert r[0] in (0,5),(e,r,v)
 if scale:
  r=run(c,'normal(ans/('+scale+'))')
  assert r[0]in (0,5),(e,r,scale)
 t=run(c,'z:=ans');assert t[0] in (0,5),(e,t)
 return integer(c,'numer(z)',v.numerator)+integer(c,'denom(z)',v.denominator)
def rising(x,n):return math.prod(x+i for i in range(n))
def suite():
 for m,n in [(1,255),(255,1),(1,2**40),(2**38,3),(3,2**33),(3,255),(4,2147483647),
             (128,128),(128,129),(255,255),(300,301),(500,500),(700,700),(839,839)]:
  yield f'Beta({m},{n})',Q(1,n*math.comb(m+n-1,m-1)),''
 for x,k in [(Q(1,2),10),(Q(3,2),120),(Q(5,3),155),(Q(8,15),126),(Q(23,49),159),
             (Q(700000001,300000001),7),(Q(2**30-1,2**31-1),9),(Q(1,2**31-1),30),(Q(7,2),509)]:
  for e in (f'Beta({x},{k})',f'Beta({k},{x})'):
   yield e,Q(math.factorial(k-1))/rising(x,k),''
 for x,k,j,base in [(Q(1,2),0,255,'pi'),(Q(1,2),128,130,'pi'),(Q(1,2),235,256,'pi'),
                    (Q(1,3),0,255,'Beta(1/3,2/3)'),(Q(2,3),99,110,'Beta(1/3,2/3)'),
                    (Q(1,4),171,121,'Beta(1/4,3/4)')]:
  yield f'Beta({x+k},{1-x+j})',rising(x,k)*rising(1-x,j)/math.factorial(k+j),base
 for n in [-201,-129,-12,-9,-8,-7,-1,0,1,7,8,9,10,110,128,200]:
  v=rising(Q(1,2),n)if n>=0 else 1/rising(Q(1,2)+n,-n)
  yield f'Gamma({2*n+1}/2)',Q(v),'sqrt(pi)'
def exact(path):
 count=large=0
 for e,v,base in suite():
  if not count%4:c=Calc(path)
  try:large+=full(c,e,v,base)
  except Exception:print('FAIL',e,base,flush=True);raise
  count+=1
 c=Calc(path)
 for x in (1,2,3,254,255):large+=integer(c,f'Gamma({x})',math.factorial(x-1))
 print('PASS exact full fractions and Gamma',count+5,'integer components over 255 bytes',large,flush=True)
def stores(path):
 tests=[('q','Gamma(256)',EXACT),('q','[1,Gamma(257)]',EXACT),
        ('q','[[1,2],[3,Gamma(1000000001/2)]]',EXACT),('q[0]','Gamma(-513/2)',EXACT),
        ('[q,r]','[3,Beta(1/2,4000)]',EXACT),('q','Beta(11111,1/2)',EXACT),
        ('q','Beta(999,999)',COMB),('q','Beta(700.,700.)',RANGE),
        ('q','Gamma(172.)',RANGE),('q','Gamma(-176.5)',RANGE),
        ('[q,r]','[11,Gamma(-190.5)]',RANGE),('q[1]','[2,Beta(600.,650.)]',RANGE)]
 for mode in (False,True):
  c=Calc(path)
  for t,rhs,reason in tests:
   init='[19,23]'if t.startswith('q[')else'19'
   value(c,'q:='+init,init);value(c,'r:=29','29')
   old=run(c,'43/47')
   e=t+':='+rhs
   x=run(c,e,mode,mode)
   assert x==(4,reason,''),(e,x,mode)
   assert run(c,'ans')==old,(e,'Ans changed')
   value(c,'q',init);value(c,'r','29');value(c,'Beta(2,3)','1/12')
 print('PASS retained q, r and Ans after',len(tests)*2,'rejections; recovery',flush=True)
def cancel(path):
 for e,hit in [(b'Gamma(257/2)',37),(b'Beta(1/2,511/2)',79),(b'Beta(300,7/5)',81)]:
  seed=b'E\t'+e+b'\t0\n'
  v=FatFs({H:snapshot(1,seed)})
  keys='4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
  req,ch,pause=session(path,keys,v,hold=3,skip=1,pause_at=('mp_mul_d',hit))
  assert req==[(b'43/47',0),(e,0),(b'ans',0)]and not ch,(e,req,ch)
  assert len(pause)==4 and pause[0]==pause[1]
  lines=b'E\t43/47\t43/47\t0.914893617021\nE\tans\t43/47\t0.914893617021\n'
  assert v.files['/calc_history.bak']==snapshot(2,seed+lines)
  print('PASS ON inside',e,'F3 paused; Ans/history preserved',flush=True)
def failure(path):
 for e,n in [('Gamma(257/2)',2),('Beta(1/2,511/2)',4),('Beta(300,7/5)',4)]:
  for seq in range(1,n+1):
   c=Calc(path);value(c,'q:=19','19');old=run(c,'43/47')
   # With A4's normal lease the 2nd heap call is the 20-byte
   # integer power result, NOT Gamma's 128-byte limbs. Check both paths.
   if has_leases(c):busy_slots(c)
   log=[]
   start=c.sym['_ZnwjRKSt9nothrow_t']&~1
   malloc=c.sym['_malloc_r']&~1
   def visit(u,pc,size,data):
    if pc==start and not log:log.append(('new',u.reg_read(UC_ARM_REG_R0)))
    if pc==malloc and 1<=len(log)<=seq:
     log.append(('_malloc_r',u.reg_read(UC_ARM_REG_R1)))
     if len(log)==seq+1:
      u.reg_write(UC_ARM_REG_R0,0);u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
   for pc in (start,malloc):c.u.hook_add(UC_HOOK_CODE,visit,begin=pc,end=pc)
   c.u.ctl_flush_tb()
   x=run(c,'q:='+e)
   assert log==[('new',20)]+[('_malloc_r',v) for v in (20,128,20,128)[:seq]],(e,seq,log)
   assert x==(4,EXACT,''),(e,seq,log,x)
   assert run(c,'ans')==old,(e,'ans',seq)
   value(c,'q','19');value(c,'Beta(2,3)','1/12')
   assert run(c,e)[0]in (0,5)
  print('PASS allocation failure',e,'positions 1..',n,'no answer/store corruption, retry OK',flush=True)
 if has_leases(c):
  c=Calc(path);value(c,'q:=19','19');old=run(c,'43/47')
  power=c.sym['_ZN4giacL16hp_integer_powerEPK6mp_intjbj']&~1
  malloc=c.sym['_malloc_r']&~1
  stage=[]
  def scale(u,pc,size,data):
   if pc==power and not stage:stage.append('power')
   elif pc==malloc and stage==['power']:
    stage.append(u.reg_read(UC_ARM_REG_R1))
    u.reg_write(UC_ARM_REG_R0,0);u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR))
  for pc in (power,malloc):c.u.hook_add(UC_HOOK_CODE,scale,begin=pc,end=pc)
  c.u.ctl_flush_tb()
  x=run(c,'q:=Gamma(257/2)')
  assert stage==['power',20] and x==(4,'Integer out of memory',''),(stage,x)
  assert run(c,'ans')==old
  value(c,'q','19')
  assert run(c,'Gamma(257/2)')[0]in (0,5)
  print('PASS Gamma scale operand with leases, distinct integer error, retry and q/Ans')
if __name__=='__main__':
 ap=argparse.ArgumentParser();ap.add_argument('elf');ap.add_argument('groups',nargs='*')
 a=ap.parse_args()
 for name in a.groups or ['stores','failure','cancel','exact']:globals()[name](a.elf)
