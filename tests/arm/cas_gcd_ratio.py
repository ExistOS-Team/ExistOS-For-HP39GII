#!/usr/bin/env python3
"""Preserve the original mixed-GCD panel; two exact deltas, not a wildcard relaxation."""
from pathlib import Path
from fractions import Fraction
import argparse
from cas_harmonic import Calc,run,big,LONG
changes={
 '(2^1282+1)/(2^1282-1)':('1',Fraction(2**1282+1,2**1282-1)),
 '(2^1900+3)/(7*2^1900+4)':('0.142857142857',Fraction(2**1900+3,7*2**1900+4))}
unchanged=['(3^421+7)/(5^297-9)','sum(1/x,x,1,60)','harmonic(100)','inv([[1/3,7/8],[3/2,-7/4]])','(1/3+1/7)^25','solve(7*x^2+9*x-3=0,x)','ifactor(32416187567*65537)','(27/99+1/11)*33']
def compare(path,base,preview=False):
 c=Calc(path);old=Calc(base)
 for e,(s,v) in changes.items():
  a=run(old,e);b=run(c,e)
  assert a==(5,LONG,s if preview else '') and b==(5,LONG,s),(e,a,b)
  for k,r in [(old,a),(c,b)]:
   assert run(k,'ans')==r and run(k,'jvar:=ans')==r
   assert big(k,'numer(jvar)',v.numerator)==big(k,'denom(jvar)',v.denominator)==1
  print('PASS exact retained and both projections, old and current:',e,a[2],s,flush=True)
 for e in unchanged:
  a=run(old,e);b=run(c,e)
  assert a==b and a[0]in (0,5),(e,a,b)
 print('PASS same eight mixed controls, two specified code-5 previews, both operands fully reconstructed',flush=True)
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('--baseline',required=True,type=Path)
 p.add_argument('--baseline-has-preview',action='store_true',help='v3.5 already has both specified previews; enforce them on both sides')
 a=p.parse_args();compare(a.elf,a.baseline,a.baseline_has_preview)
