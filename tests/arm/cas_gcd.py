#!/usr/bin/env python3
"""ARM926 GCD primitive contract and in-worker agreement, no flash or source writes.
PYTHONPATH=/path/to/tests/arm:/path/to/arm-sim python3 -B cas_gcd.py NEW.elf [--baseline OLD.elf]
"""
import argparse,struct,math,random
from pathlib import Path
from numeric import Calc,begin,take
from calc import ENGINE
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_LR,UC_ARM_REG_PC,UC_ARM_REG_R0,UC_ARM_REG_R1
MASK=(1<<28)-1
class Probe:
 def __init__(self,path):
  self.c=c=Calc(path); self.u=c.u;self.active=False;self.allocations=[]
  self.sites=[]
  # A4 may satisfy a request from a limb lease, without entering the
  # C allocator. Observe the libtommath boundary in that configuration.
  self.leases='hp39_digit_lease' in c.sym and 'calloc' not in c.sym
  init=('mp_init','mp_init_size') if self.leases else ('calloc',)
  grow='mp_grow' if self.leases else 'realloc'
  for k in init+(grow,'mp_clear'):
   addr=c.sym[k]&~1
   def hook(u,pc,size,tag):
    if not self.active:return
    if tag=='mp_clear':
     self.clears+=int(c.read32(u.reg_read(UC_ARM_REG_R0)+12)!=0)
     return
    if tag=='mp_grow' and c.read32(u.reg_read(UC_ARM_REG_R0)+4)>=u.reg_read(UC_ARM_REG_R1):
     return
    self.allocations.append(tag)
    if self.fail==len(self.allocations):
     if self.leases and tag in init:u.mem_write(u.reg_read(UC_ARM_REG_R0)+12,bytes(4))
     u.reg_write(UC_ARM_REG_R0,0xfffffffe if self.leases else 0);u.reg_write(UC_ARM_REG_PC,u.reg_read(UC_ARM_REG_LR));return
    self.constructed+=int(tag in init)
   self.sites.append(self.u.hook_add(UC_HOOK_CODE,hook,k,begin=addr,end=addr))
  self.u.ctl_flush_tb()
 def put(self,p,n,room=0):
  x=abs(n);v=[]
  while x:v.append(x&MASK);x>>=28
  cap=max(len(v),room,1)
  if self.leases:
   addr=self.c.call(self.c.sym['_calloc_r'],self.c.read32(self.c.sym['_impure_ptr']),cap,4)
  else:
   addr=self.c.call(self.c.sym['calloc'],cap,4)
  assert addr
  if v:self.u.mem_write(addr,struct.pack('<%dI'%len(v),*v))
  self.u.mem_write(p,struct.pack('<4I',len(v),cap,int(n<0),addr))
 def get(self,p):
  used,cap,sign,addr=struct.unpack('<4I',self.u.mem_read(p,16))
  assert used<=cap and sign in (0,1) and addr,(used,cap,sign,addr)
  if not used:assert not sign;return 0
  digits=struct.unpack('<%dI'%used,self.u.mem_read(addr,4*used))
  assert digits[-1] and max(digits)<=MASK
  return (-1 if sign else 1)*sum(n<<(28*i)for i,n in enumerate(digits))
 def attempt(self,x,y,alias,fail=0,legacy=False):
  c=self.c;p=ENGINE+0x7200;q=p+16;r=q+16
  self.put(p,x);self.put(q,y);self.put(r,51)
  rhs=p if alias>=3 else q
  dest=p if alias in (1,4) else q if alias==2 else r
  expected=math.gcd(x,x if rhs==p else y)
  self.allocations=[];self.clears=self.constructed=0;self.fail=fail;self.active=True
  ret=c.call(c.sym['mp_gcd'],p,rhs,dest)
  self.active=False
  assert ret==(0xfffffffe if fail else 0),(ret,alias,fail,self.allocations)
  vals=[self.get(a)for a in (p,q,r)]
  wanted=[x,y,51]
  if not fail:wanted[(dest-p)//16]=expected
  changed=int(vals!=wanted);leak=self.constructed-self.clears
  if changed or leak:
   assert legacy and fail and leak>=0,(x.bit_length(),y.bit_length(),alias,fail,leak,changed,self.allocations)
   assert all(vals[i]==wanted[i] for i in range(3) if (dest-p)//16!=i)
  for a in (p,q,r):c.call(c.sym['mp_clear'],a)
  return len(self.allocations),leak,changed
def faults(path,legacy=False):
 a=(1<<1901)+3;b=(1<<1911)-1;t=(1<<896)-3
 tests=[(0,0),(0,-a),(-b,0),(-14,28),(3<<100,5<<100),(-a,77),(37,-b),(-a,b),
        (a,a*3),(a<<300,-b<<300),(t,t),(t*7,t),(t<<100,t*3<<100)]
 nf=leaks=partial=0;samples=[]
 # Reinitialize periodically so old orphaned buffers stay inside the comparison VM.
 for i,(x,y) in enumerate(tests):
  if i in (0,5,9):p=Probe(path)
  for alias in range(5):
   count=p.attempt(x,y,alias)[0]
   for pos in range(1,count+1):
    _,leak,changed=p.attempt(x,y,alias,pos,legacy)
    if leak or changed:samples.append((i,alias,pos,leak,changed))
    nf+=1;leaks+=int(leak>0);partial+=changed
   p.attempt(x,y,alias)
 if legacy:assert leaks and partial,(nf,leaks,partial)
 else:assert nf>=120 and not leaks and not partial
 print('PASS',('old witness' if legacy else 'GCD allocation/recovery'),nf,'positions,',leaks,'unbalanced,',partial,'partial',samples[:3],flush=True)
def direct(path):
 rng=random.Random(482639)
 p=Probe(path);pairs=[(0,0),(-1,0),(0,-9),(45,-15),(-28,45),(3<<250,5<<300),(-31<<200,31<<200)]
 for n in (27,28,29,55,56,57,83,84,85,224,556,894,895,896,897,1023,1024,2051,4096):
  z=1<<n
  pairs.extend([(z-1,z+3),(z+1,-z-1),(z+1,z*(1<<55)-5),(z+7,-(z+7)*15),
                (z-1,(1<<(max(1,n//2)))-1),(z-3,2**28-1),(z*(z-1),z*13)])
 for i in range(160):
  n=rng.randrange(1,2100);m=n+(i%61)-30
  x=rng.getrandbits(n)|1;y=rng.getrandbits(max(m,1))|1
  if i%7==0:x=(x>>28<<28)|(y&MASK)
  if i%7==1:x=(y>>55<<55)|rng.getrandbits(55)|1
  if i%7==2:x=(1<<(i%28+1))+1
  t=(rng.getrandbits(i%65)|1)<<rng.randrange(0,113)
  pairs.append((x*t if i%2 else -x*t,-y*t if i%3 else y*t))
 count=0
 for i,(x,y) in enumerate(pairs):
  for k in (range(5) if i%17==0 else [i%3]):
   p.attempt(x,y,k);count+=1
 print('PASS',count,'signed GCD direct calls with exact capacities, zero/same-object/alias and limb boundaries',flush=True)
def worker(path,old=None):
 c=Calc(path);prior=Calc(old) if old else None
 def ask(z,s,dec=False):
  begin(z,s,dec);z.worker();return take(z)
 cases=[('gcd(2^1024-1,2^768-1)',str(2**256-1)),('gcd(-3^251-11,-2^513-4)',str(math.gcd(3**251+11,2**513+4))),
        ('gcd(2^1901+7,3^41+17)',str(math.gcd(2**1901+7,3**41+17))),('gcd(2^1282+1,2^1282-1)','1'),
        ('gcd(-10,0)','10'),('gcd(-16,-28)','4'),('bitand(-4294967297,4294967295)','1'),
        ('bitor(-4294967297,4294967295)','8589934591'),('bitxor(-4294967297,4294967295)','8589934590')]
 for s,t in cases:
  out=ask(c,s);assert out[:2]==(0,t),(s,out,t)
  if old:assert ask(prior,s)==out
 more=['(2^1282+1)/(2^1282-1)','(2^1900+3)/(7*2^1900+4)','(3^421+7)/(5^297-9)',
       'sum(1/x,x,1,60)','harmonic(100)','inv([[1/3,7/8],[3/2,-7/4]])','(1/3+1/7)^25',
       'solve(7*x^2+9*x-3=0,x)','ifactor(32416187567*65537)','(27/99+1/11)*33']
 if old:
  for s in more:
   a=ask(c,s);b=ask(prior,s);assert a==b and a[0]in (0,5),(s,a,b)
 assert ask(c,'1+2')[1]=='3' and ask(c,'ans+3')[1]=='6'
 print('PASS',len(cases)+(len(more) if old else 0),'worker answers and Ans reuse',flush=True)
if __name__=='__main__':
 a=argparse.ArgumentParser();a.add_argument('elf',type=Path);a.add_argument('--baseline',type=Path);a.add_argument('--old-faults',action='store_true')
 args=a.parse_args()
 if args.old_faults:
  assert args.baseline;faults(args.baseline,True)
 faults(args.elf);direct(args.elf);worker(args.elf,args.baseline)
