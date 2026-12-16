#!/usr/bin/env python3
"""Interaction of ON, direct assignments, aliases, scratch refusal and snapshot publication."""
from cas_abort_store import *
def replay(elf,fault):
 v=FatFs({PRIMARY:SLOT})
 c=Calc(elf,volume=v);fused='hp39_sqrt_integer'in c.sym;z=None
 if fused:
  z=Gate(elf);c=z.c;v=z.v
 s,h=('hp39_sqrt_integer',1)if fused else ('mp_sqrt',2)
 for d in (False,True):
  old=ev(c,'43/47')
  pause(c,'q:=(b:=sqrt(a))',s,h,d)
  assert ev(c,'ans')==old and ev(c,'q')[1]=='19' and ev(c,'b')[1]==str(B)
  if z:z.fail('q:=sqrt(a)',4,d);z.unchanged()
  assert ev(c,'sqrt(81)')[:2]==(0,'9')
 # A previous completed store must be retained even when a later store in
 # the same statement is cancelled. Repeat with an alias and then a matrix.
 old=ev(c,'43/47')
 pause(c,'q:=(l[0]:=7)+sqrt(a)',s,h)
 assert ev(c,'ans')==old and ev(c,'q')[1]=='19' and ev(c,'l')[1]=='[7,2,3]'
 assert ev(c,'M1[1,0]+=sqrt(81)')[:2]==(0,'[[1,2],[12,4]]')
 assert ev(c,'q:=sqrt(b)')[:2]==(0,'65536')
 assert ev(c,'b:=a')[1]==str(A)
 old=ev(c,'43/47');pause(c,'q:=sqrt(b)',s,h,True)
 assert ev(c,'ans')==old and ev(c,'b')[1]==str(A) and ev(c,'a')[1]==str(A)
 assert ev(c,'q')[1]=='65536'
 # store alias on success; the source remains the original big integer
 assert ev(c,'b:=sqrt(b)')[1]==str(2**70+3)
 assert ev(c,'a')[1]==str(A)
 if fault=='open':v.fail_save=True
 if fault=='short':v.short_write=29
 out=c.shutdown();assert v.files[PRIMARY]==SLOT
 want=f'M1\t[[1,2],[12,4]]\na\t{A}\nb\t{2**70+3}\nl\t[7,2,3]\nq\t65536\n'.encode()
 n=FatFs(v.files);r=Calc(elf,volume=n)
 if fault=='ok':
  assert out==want and n.files[ALTERNATE]==snapshot(5,want),(out,want)
  expected=(A,2**70+3,'[7,2,3]','[[1,2],[12,4]]',65536)
 else:
  assert out is None
  expected=(A,B,'[1,2,3]','[[1,2],[3,4]]',19)
 for expr,x in zip(('a','b','l','M1','q'),expected):assert ev(r,expr)[1]==str(x),(expr,x)
 assert r.shutdown() is None and not n.writes
 print('PASS',fault,'fused',fused,'ON direct and nested, earlier mutation, aliases, retry, matrix and second shutdown clean',flush=True)
if __name__=='__main__':
 for fault in ['ok','short','open']:replay(Path(sys.argv[1]),fault);gc.collect()
