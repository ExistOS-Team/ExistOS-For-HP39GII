#!/usr/bin/env python3
"""Actual ARM feedback for nonconstant numerator, equal-order feedthrough."""
import hashlib,sys,math
from pathlib import Path
from feedback_tuning import sh,check_hist
p=Path(sys.argv[1]);print('ELF',hashlib.sha256(p.read_bytes()).hexdigest(),flush=True)
# G=(s+1)/(s^2+2s+2), K=3 -> T=3(s+1)/(s^2+5s+5).
base='F2 LEFT 1 DOWN 2 LEFT 1 RIGHT RIGHT 2 F5 F3 3 '
# G=(s+1)/(s+2), K=2 -> direct term y(0+)=2/3.
proper='F2 LEFT 1 RIGHT DOWN 2 F5 F3 2 '
for lang in (0,1):
 for label,keys,expected in (
   ('two coefficient additions',base+'F4 F5 ENTER . .',((-5-math.sqrt(5))/2,0)),
   ('open nonconstant numerator',base+'F5 SH F4 1 F5 ENTER . .',20*math.log10(3*math.sqrt(2/5))),
   ('closed equal-order feedthrough',proper+'F3 SH F4 0 F5 ENTER . .',2/3),
 ):
   d,rows=sh(p,lang,keys);check_hist(d,expected);print('PASS',lang,label,expected,flush=True)
