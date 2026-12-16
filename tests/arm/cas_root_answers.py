#!/usr/bin/env python3
"""Closed forms, exact roots around allocation and representation boundaries, sign and branch agreement."""
from cas_root_scope import *
from math import sqrt,isfinite
import random
from decimal import Decimal,localcontext
def tests(elf,baseline):
 c=Calc(elf);old=Calc(baseline)if baseline else None
 rng=random.Random(201226)
 small=large=0
 nums=[0,1,2,3,4,7,13,256,16383,16384,32767,32768,46339,46340,46341,65535,65536,2**27-1,2**27,2**28-1,2**28,2**31-1,2**31,2**31+1,2**32-1,2**32,2**32+1]
 nums+=[rng.randrange(1,2**rng.randrange(3,221))for _ in range(26)]
 for r in nums:
  e='sqrt('+str(r*r)+')';u=ev(c,e);assert u[:2]==(0,str(r)),(e,u)
  if old:assert ev(old,e)==u,(e,'legacy')
  small+=1
 for exponent in [14,15,27,28,29,30,31,32,33,55,56,57,127,128,129,160,447,448,449,511,512,767,839,840,841,867,868,869,895,896,897,1023,1119,1279,1536,1791,1792,1793]:
  for delta in ['-1','+3']:
   a=f'(2^{exponent}{delta})';e=f'sqrt({a}^2)-{a}';u=ev(c,e);assert u[:2]==(0,'0'),(e,u)
   large+=1
 print('PASS',small,'exact integer roots including signed32 boundaries; baseline',bool(old),'and',large,'exact difference identities before rendering',flush=True)
 reference={'sqrt(128*105*955049953)':'8*sqrt(200560490130)','sqrt(2^64*105*955049953)':'4294967296*sqrt(100280245065)',
            'sqrt(2^-56)':'1/268435456','sqrt(-2147395600)':'46340*i','sqrt(-2^128)':'18446744073709551616*i',
            'sqrt(-2^32)':'65536*i','sqrt(3+4*i)':'2+i','sqrt([-4,9,16])':'[2*i,3,4]','sqrt(x^2)':'abs(x)',
            'sqrt((x+1)^2)':'abs(x+1)','sqrt(81%13)':'4 % 13','sqrt(49/64)':'7/8','sqrt(128/81)':'8/9*sqrt(2)'}
 for expr,want in reference.items():
  r=ev(c,expr);assert r[:2]==(0,want),(expr,want,r)
  if old:assert r==ev(old,expr),expr
 print('PASS',len(reference),'known branches incl residue impostors, complex, rational, modulo and assumptions',flush=True)
 if old:
  n=0
  for e in ['sqrt(2)','sqrt(3)','sqrt(6)','sqrt(99991)','sqrt(-2)','sqrt(1/3)','sqrt(0.25)','sqrt(1.0e-12)','sqrt(3+4*i)',
             'sqrt(-3+4*i)','sqrt(0+4*i)','sqrt(x^2)','sqrt([4,9,25])','sqrt(81%13)','sqrt(128*105*955049953)',
             'sqrt(2^32)','sqrt((2^127+3)^2)','sqrt(-1.0)','sqrt(81)+sqrt(2)','sqrt(2/3)*sqrt(6)','sqrt(2^60+1)',
             'normal(sqrt(2+sqrt(2))*sqrt(2-sqrt(2)))','rref([[sqrt(3),sqrt(2),1],[1,2,3]])']:
   for dec in (False,True):
    for deg in (False,True):
     got=ev(c,e,dec,deg);prior=ev(old,e,dec,deg)
     assert got==prior,(e,dec,deg,prior,got)
     n+=1
  print('PASS',n,'previous EXACT/DEC and RAD/DEG result triples, text and alternates',flush=True)
 with localcontext()as ctx:
  ctx.prec=80;err=Decimal(0);n=0
  for r in [2,3,5,7,6,11,49,81,103,377,4294967296,(2**70+3)**2,(2**127+3)**2]:
   s=ev(c,f'sqrt({r})',True)
   assert s[0]==0 and isfinite(float(s[1])),s
   t=Decimal(r).sqrt();q=abs(Decimal(s[1])/t-1)
   assert q<Decimal('6e-12'),(r,t,s,q)
   err=max(err,q);n+=1
  print('PASS',n,'independent 80-digit decimal reference; max relative error',format(err,'.15E'),flush=True)
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('--baseline',type=Path);a=p.parse_args();tests(a.elf,a.baseline)
