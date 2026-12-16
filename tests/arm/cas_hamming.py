#!/usr/bin/env python3
"""ARM Hamming regression and legacy bit compatibility. Dedicated old-witness mode, not a hardware test."""
from pathlib import Path
import argparse,random
from numeric import Calc,begin,take
from calc import READ
from fatfs import FatFs,PRIMARY,ALTERNATE,snapshot
from fd import H,session,DEC
from unicorn import UC_HOOK_CODE
A=(1<<60)+1;B=(1<<64)+5;C=(1<<50)+3
def ask(c,s,dec=False):
 begin(c,s,dec);c.worker();return take(c)
def val(c,s,v,dec=False):
 z=ask(c,s,dec);assert z[0]==0 and z[1]==str(v),(s,dec,z,v)
def list_s(x):return f'[{x},{C}]'
def mat_s(x):return f'[[{x},{C}],[17,19]]'
def same(c,x):
 for s,v in [('a',A),('q',x),('b',x),('L1',list_s(x)),('M1',mat_s(x))]:val(c,s,v)
def writes(c):
 for s,t in [('a:=2^60+1',A),('b:=2^64+5',B),('q:=b',B),('L1:=[b,2^50+3]',list_s(B)),('M1:=[[b,2^50+3],[17,19]]',mat_s(B))]:val(c,s,t)
 same(c,B)
def archive(x):
 return ('L1\t'+list_s(x)+'\nM1\t'+mat_s(x)+f'\na\t{A}\nb\t{x}\nq\t{x}\nz\t3\n').encode()
def persisted(path,old=False):
 volume=FatFs();c=Calc(path,volume=volume)
 writes(c)
 hits=[]
 # A checked high-level adapter can allow the linker to discard all
 # three legacy primitives. Monitor the replacement itself in that case.
 names=('mp_xor','mp_and','mp_or')
 if not all(k in c.sym for k in names):
  pair,=(s for s in c.sym if 'L11hp39BitPair' in s and not s.startswith('___'))
  assert not old and not any(k in c.sym for k in names)
  names=(pair,)
 for k in names:
  addr=c.sym[k]&~1;c.u.hook_add(UC_HOOK_CODE,lambda u,pc,size,name:hits.append(name),k,begin=addr,end=addr)
 c.u.ctl_flush_tb()
 val(c,'hamdist(a,b)',0 if old else 3);val(c,'ans',0 if old else 3)
 same(c,A if old else B)
 val(c,'hamdist(7,L1[0])',0 if old else 2);val(c,'ans',0 if old else 2)
 same(c,7 if old else B)
 val(c,'hamdist(7,M1[0,0])',0 if old else 2)
 same(c,7 if old else B)
 if old:assert hits==['mp_xor']*3,hits
 else:
  assert not hits,hits
  val(c,'hamdist(b,b)',0);val(c,'b',B);val(c,'hamdist(7,ans)',2)
  val(c,'b',B);val(c,'hamdist(ans,7)',2)
  val(c,'hamdist(a,b)',3,True);val(c,'ans+12',15)
  same(c,B)
 x=7 if old else B
 val(c,'z:=3',3)
 payload=c.shutdown();assert payload==archive(x),(old,payload)
 slot=volume.files[PRIMARY];fresh=Calc(path,snapshot=slot);same(fresh,x)
 assert fresh.grid(READ,'L1')==[[str(x)],[str(C)]]
 assert fresh.grid(READ,'M1')==[[str(x),str(C)],['17','19']]
 print('PASS',('D6 contamination witness' if old else 'read-only result'),'b,q,L1,M1 after shutdown and a new VM',x,'mp_xor',hits.count('mp_xor'),flush=True)
 if old:return
 for d in (0,1):
  expr=b'hamdist(a,b)';start=b'E\t'+expr+b'\t0\n';v=FatFs({H:snapshot(1,start),PRIMARY:slot})
  req,modes,frames=session(path,(DEC if d else '')+'UP F1 ENTER . . F3 F3 SH ENTER ENTER . .',v)
  assert req==[(expr,d),(b'ans',d)] and modes==([1]if d else []),(req,modes)
  k=b'A' if d else b'E';expected=start+k+b'\t'+expr+b'\t3\n'+k+b'\tans\t3\n'
  assert v.files['/calc_history.bak']==snapshot(2,expected)
  assert v.files[PRIMARY]==slot and ALTERNATE not in v.files
 print('PASS EXACT/DEC history recall, F3, Ans, exact saved variable bytes',flush=True)
def magnitude(x,y):
 # Preserve historical HP39 bitxor inputs, not a new signed-integer convention.
 if abs(x)<1<<31 and abs(y)<1<<31:return ((x^y)&0x7fffffff).bit_count()
 f=lambda n:abs(n) if abs(n)>=1<<31 else n&0xffffffff
 return (f(x)^f(y)).bit_count()
def integers(path):
 c=Calc(path);count=0
 for left in (0,1,-1,-2,7,2**28-1,-2**29,2147483647,2**31,2**60+1,-(2**61-1),2**128+9):
  for right in (0,1,-1,3,-7,1<<29,-2147483647,2**31,-(2**32+1),2**64+5,-(2**115-7)):
   val(c,'hamdist(%s,%s)'%(left,right),magnitude(left,right));count+=1
 rng=random.Random(53891)
 for i in range(112):
  n=rng.choice([31,32,55,56,57,63,64,112,127,128,129,224,512,767,896,1024,1280,1701,1901])
  r=rng.randrange(31,1100);a=rng.randrange(1,1<<29);b=rng.randrange(1,1<<28)
  x,y=(1<<n)+a,(1<<r)-b
  sx='(-2^%d-%d)'%(n,a) if i&1 else '(2^%d+%d)'%(n,a)
  sy='(-2^%d+%d)'%(r,b) if i&2 else '(2^%d-%d)'%(r,b)
  if i&1:x=-x
  if i&2:y=-y
  val(c,'hamdist('+sx+','+sy+')',magnitude(x,y));count+=1
 for n in [31,32,56,112,127,224,512,768,1024,1900]:
  val(c,'hamdist(2^%d-1,0)'%n,n);count+=1
 print('PASS',count,'independent signed/word/limb Hamming oracles',flush=True)
def compatible(path,legacy):
 a,b=Calc(path),Calc(legacy)
 count=0
 def pair(s):
  nonlocal count
  x=ask(a,s);y=ask(b,s);assert x==y,(s,x,y);count+=1
 for x,y in [(0,-1),(7,3),(-1,2**63),(2**50+13,-1),(-2**32-1,2**32-1),
             (-(2**45+7),2**45+7),(2**84+5,-(2**88+3)),(2**80+17,-(2**80+91))]:
  pair('a:='+str(x));pair('b:='+str(y));pair('q:=b');pair('M1:=[[a,b],[q,1]]')
  for op in ['bitand','bitor','bitxor']:
   for args in ('a,b','b,a','a,a','b,b','M1[0,0],q'):pair(op+'('+args+')')
   for s,v in [('a',x),('b',y),('q',y)]:
    val(a,s,v);val(b,s,v)
   pair('M1')
 for s in ['bitnot(5)','bitnot(-7)','bitnot(2^90)','hamdist(7,3)','hamdist(-1,0)',
           'hamdist([1,2],[1,3])','hamdist([1,2],[1,2])','hamdist([[1,2],[3,4]],[[1,2],[4,5]])',
           'hamdist(x,1)','hamdist("abc","abf")','hamdist(1,2,3)','hamdist(1/2,2)','hamdist(2.5,3)']:
  pair(s)
 print('PASS',count,'legacy comparisons incl bitand/bitor/bitxor, order, aliases, vectors, symbolic/short inputs',flush=True)
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('--baseline',type=Path);p.add_argument('--witness',action='store_true');x=p.parse_args()
 if x.witness:assert x.baseline;persisted(x.baseline,True)
 persisted(x.elf);integers(x.elf)
 if x.baseline:compatible(x.elf,x.baseline)
