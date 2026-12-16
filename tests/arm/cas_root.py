#!/usr/bin/env python3
"""Raw ARM root contract, preserving exact previous integer semantics. Use cas_gcd.py's guarded allocator."""
from cas_gcd import Probe,ENGINE
from pathlib import Path
import math,sys,random,struct
class Roots(Probe):
 def attempt(self,x,alias=False,fail=0,op='both',spare=0):
  c=self.c;p=ENGINE+0x7200;q=p+16;r=q+16
  self.put(p,x);self.put(q,-51,spare)
  dst=p if alias else q
  def snapshot(ptr):
   m=bytes(self.u.mem_read(ptr,16));_,cap,_,addr=struct.unpack('<4I',m)
   return m+bytes(self.u.mem_read(addr,4*cap))
  before=(snapshot(p),snapshot(q));self.u.mem_write(r,b'\xcd'*8)
  self.allocations=[];self.clears=self.constructed=0;self.fail=fail;self.active=True
  if op=='wrap':rc=c.call(c.sym['mp_sqrt'],p,dst)
  elif op=='flag':rc=c.call(c.sym['mp_is_square'],p,r)
  else:rc=c.call(c.sym['hp39_sqrt_integer'],p,0 if op=='check' else dst,r)
  self.active=False
  assert rc==(-2 if fail else -3 if x<0 else 0)&0xffffffff,(x.bit_length(),op,fail,rc)
  assert self.clears==self.constructed,(x.bit_length(),op,fail,self.clears,self.constructed)
  expected=math.isqrt(max(0,x))
  if op!='wrap':
   flag=c.read32(r);assert flag==int(not fail and x>0 and expected**2==x),(x.bit_length(),op,fail,flag)
  assert c.read32(r+4)==0xcdcdcdcd
  for j,a in enumerate((p,q)):
   if not rc and op not in ['check','flag'] and a==dst:assert self.get(a)==expected,(op,x.bit_length(),alias)
   else:assert snapshot(a)==before[j],(op,x.bit_length(),alias,fail)
  for a in (p,q):c.call(c.sym['mp_clear'],a)
  return len(self.allocations)
def test(path):
 p=Roots(path);c=p.c;rng=random.Random(460029)
 op=['both','check'];small='hp39_sqrt_u32'in c.sym
 for n,s in [('wrap','mp_sqrt'),('flag','mp_is_square')]:
  if s in c.sym:op.append(n)
 probes=failures=single=residues=0
 if small:
  nums=[0,1,2,3,4,7,15,16,17,2**32-1,2**31,2**31-1]
  for t in [2,3,63,128,255,256,4095,4096,8191,8192,16383,16384,32767,32768,46340,46341,65534,65535]:
   nums.extend([t*t+j for j in (-1,0,1)])
  nums.extend(rng.getrandbits(32)for i in range(111))
  for n in nums:assert c.call(c.sym['hp39_sqrt_u32'],n)==math.isqrt(n);single+=1
 def one(x,mode,alias=False,inject=False,spare=0):
  nonlocal probes,failures
  nf=p.attempt(x,alias,0,mode,spare);probes+=1
  if inject:
   for i in range(nf):
    p.attempt(x,alias,i+1,mode,spare);failures+=1
 for i,e in enumerate([0,1,2,13,14,15,26,27,28,29,31,32,54,55,56,57,82,83,84,85,111,112,113,167,168,169,447,837,839,840,841,867,868,869,895,896,897,1023,1792,2051,3072]):
  u=1<<e
  for j,x in enumerate([-u,0,u-1,u,u+1,(u-1)**2,(u+3)**2,(u+3)**2-1,(u+3)**2+1,(u+3)**2+2*(u+3)]):
   one(x,'both',bool((i+j)%2),j==6)
   if j in (0,3,6,9):
    for m in op[1:]:one(x,m,bool((i+j)%2),j==6 and i%5==0)
   if j==6:one(x,'both',False,True,(2*e+27)//28+9)
 for i in range(159):
  n=rng.randint(57,2700)
  x=(1<<(n-1))|rng.getrandbits(n-1)
  one(x,op[i%len(op)],i%3==0,i%29==0)
 if 'hp39_square_candidate'in c.sym:
  a=ENGINE+0x7200
  # A nonsquare can pass every residue class. Verify the marker *and* the full check.
  prod=128*105*955049953
  for n in range(1,81):
   x=(1<<((n*115)%2381))+n
   for z in [x*x,x*x+prod,(x+1)**2+prod*(n+3),rng.getrandbits(n+100)]:
    p.put(a,z)
    ok=c.call(c.sym['hp39_square_candidate'],a)
    c.call(c.sym['mp_clear'],a)
    assert ok==int(z!=0 and all(z%m in {q*q%m for q in range(m)}for m in (128,105,11,13,17,19,23,29,31))),(n,z.bit_length(),ok)
    if z==x*x+prod:one(z,'check')
    residues+=1
 print('PASS ARM',','.join(op),'raw',probes,'failure positions',failures,'single u32',single,'residue oracles',residues,'aliases, canonical shape and donor bytes stable',flush=True)
if __name__=='__main__':test(Path(sys.argv[1]))
