#!/usr/bin/env python3
"""Exercise the exact signed conversion entry points linked for the calculator.
Watch every byte written into a nominal const source during a read, not just final equality.
"""
import argparse,random,struct
from pathlib import Path
from cas_gcd import Probe,ENGINE
from unicorn import UC_HOOK_MEM_WRITE,UC_HOOK_CODE
U32=(1<<32)-1
GET='_Z10mpz_get_siRK6mp_int'
SET='_Z10mpz_set_siR6mp_inti'
INI='_Z15mpz_init_set_siR6mp_intl'
def test(elf,old=False):
 a=Probe(elf);c=a.c;addr=ENGINE+0x7200;dst=addr+16
 assert all(s in c.sym for s in [GET,SET,INI])
 active=False;hits=[];digits=[];steps=0;low=high=0
 def wr(u,access,p,size,x,_):
  if not active:return
  if p<addr+16 and p+size>addr:hits.append((p-addr,size,x))
  if p<high and p+size>low:digits.append((p-low,size,x))
 def instruction(*args):
  nonlocal steps
  if active:steps+=1
 hooks=[c.u.hook_add(UC_HOOK_MEM_WRITE,wr),c.u.hook_add(UC_HOOK_CODE,instruction)]
 c.u.ctl_flush_tb()
 r=random.Random(757)
 values=[0]
 for i in [1,2,4,7,15,16,27,28,29,30,31,32,33,55,56,57,63,64,65,100,249,448,896,1791,2048]:
  for v in [(1<<i)-1,1<<i,(1<<i)+1,(1<<i)+2**31]:values.extend([v,-v])
 values+=[(1 if i&1 else -1)*r.getrandbits(r.randrange(1,2001))for i in range(74)]
 nw=ns=nn=sn=0
 for v in values:
  a.put(addr,v)
  low=c.read32(addr+12);high=low+c.read32(addr+4)*4
  def snap():return bytes(c.u.mem_read(addr,16))+bytes(c.u.mem_read(low,high-low))
  before=snap();steps=0;hits.clear();digits.clear();active=True
  result=c.call(c.sym[GET],addr)
  active=False
  assert result==(v&U32),(v,result)
  assert snap()==before and not digits,(v,digits)
  assert hits==([(8,4,0),(8,4,1)]if old and v<0 else []),(v,hits)
  nw+=len(hits);ns+=steps;nn+=int(v<0)
  c.call(c.sym['mp_clear'],addr)
 print('PASS',len(values),'signed low words;',nn,'negative; writes to const structure',nw,'digit writes 0; get instructions',ns,flush=True)
 c.call(c.sym['mp_init'],dst)
 for v in [-2**31,-2**31+1,-(2**28+1),-2**28,1-2**28,-7,-1,0,1,7,2**28-1,2**28,2**28+1,2**31-1]+[r.randrange(-2**31,2**31)for _ in range(100)]:
  c.call(c.sym[INI],addr,v&U32)
  assert a.get(addr)==v,('init',v,a.get(addr))
  c.call(c.sym[SET],dst,v&U32)
  assert a.get(dst)==v,('set',v,a.get(dst))
  c.call(c.sym['mp_clear'],addr);sn+=1
 c.call(c.sym['mp_clear'],dst)
 print('PASS',sn,'signed init and set pairs including 32-bit minima and maxima',flush=True)
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('--old',action='store_true');x=p.parse_args();test(x.elf,x.old)
