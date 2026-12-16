#!/usr/bin/env python3
"""Check real mp_init result capacity when the two limb lengths straddle it."""
from cas_bitpair import *
from cas_gcd import ENGINE
import sys
def test(elf):
 z=Gate(elf);c=z.c;p=ENGINE+0x7200
 assert c.call(c.sym['mp_init'],p)==0
 cap=c.read32(p+4);c.call(c.sym['mp_clear'],p)
 assert cap==32,cap
 n=f=0
 for e in [28*cap+t for t in (-2,-1,0,1,2)]+[1791,1792,1793]:
  for op in OPS:
   # Equal exponents cancel XOR. AND uses shorter length; a shorter right
   # operand by one bit crosses the limb boundary only at exactly 28*cap.
   rhs=e-1 if op=='bitand'else e
   core=f'{op}(2^{e}+7,2^{rhs}+17)'
   exp={'bitand':'1','bitor':f'2^{e}+23','bitxor':'22'}[op]
   should_grow=(rhs if op=='bitand' else e)>=cap*28
   z.trace=[];z.goal=None;z.hit=False;z.live=True
   result=ev(c,core);z.live=False
   assert z.trace[:4]==['pair','holder','digits']+(['grow']if should_grow else []),(e,op,z.trace)
   if op=='bitor':
    assert result[0]==5 # Long exact rendering; not counted as a successful numeric result.
    assert ev(c,f'hamdist({core},{exp})')[:2]==(0,'0')
   else:assert result[:2]==(0,exp),(core,result)
   n+=1
   if should_grow:
    z.fail('q:='+core,'grow');z.unchanged();f+=1
 assert z.c.shutdown() is None and not z.v.writes and z.v.files[PRIMARY]==SLOT
 print('PASS mp_init capacity',cap,'limbs; allocating boundary',n,'numeric probes;',f,'forced growth refusals; no write')
if __name__=='__main__':test(Path(sys.argv[1]))
