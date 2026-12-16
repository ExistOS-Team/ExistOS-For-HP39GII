#!/usr/bin/env python3
"""H8 + wide-ratio interaction checks, using independent exact rational and Decimal references."""
import argparse,gc
from pathlib import Path
from decimal import Decimal as R,localcontext,ROUND_HALF_EVEN
from cas_harmonic import Calc,run,value,big,LONG,ref,DEC,SIZE,LIMIT
from cas_wide_ratio import hit,frames,session,H,FatFs,snapshot

samples=[
 ('harmonic(1000)',ref(1,1000)),
 ('harmonic(2,500)',ref(1,500,2)),
 ('sum(1/x,x,-1000,-1)',-ref(1,1000)),
 ('sum(1/x^2,x,-500,-1)',ref(1,500,2))]
def round_ref(val,d):
 with localcontext() as ctx:
  ctx.prec=80
  raw=R(val.numerator)/R(val.denominator)
  return raw.quantize(R(1).scaleb(raw.adjusted()-d+1),rounding=ROUND_HALF_EVEN)
def widths(path):
 n=0
 for sci in (0,1):
  c=Calc(path);calls=hit(c);value(c,f'scientific_format({sci})',sci)
  for digits in (1,2,6,9,11,12,13):
   value(c,f'Digits({digits})',digits)
   for i,(e,v) in enumerate(samples):
    calls.clear();r=run(c,e,False,(digits+i)%2)
    want=round_ref(v,digits)
    assert r[:2]==(5,LONG) and r[2] and R(r[2])==want and calls==['round','round'],(e,digits,sci,want,r,calls)
    assert run(c,'ans')==r
    n+=1
  gc.collect()
 print('PASS',n,'certified signed wide F3 cells, AUTO/SCI exact replay and alternating angle',flush=True)
def reuse(path):
 for e,v in samples:
  c=Calc(path)
  r=run(c,e);assert r[:2]==(5,LONG)
  assert run(c,'z:=ans')==r
  assert run(c,'ans')==r
  dec=run(c,'ans',True)
  assert dec[0]==0 and R(dec[1])==round_ref(v,12),(e,dec)
  assert big(c,'numer(z)',v.numerator)==1
  assert big(c,'denom(z)',v.denominator)==1
  gc.collect()
 print('PASS 4 exact long Ans, DEC replay and scalar variable, all eight integer components by disjoint chunks',flush=True)
def boundaries(path):
 c=Calc(path);calls=hit(c)
 for text in ('2^3800','-2^3800','250!','Beta(700,700)','comb(1693,846)','(2^612+1)/(2^1632+1)'):
  calls.clear();r=run(c,text)
  assert r==(5,LONG,'') and 'radix'not in calls,(text,r,calls)
  if text.endswith('1632+1)'):continue # outside preview band, not a DEC overflow
  expected=(4,'DEC out of range - retry EXACT','')
  assert run(c,'ans',True)==expected,text
  assert run(c,'ans')==r
  assert run(c,text,True)==expected
  assert run(c,'ans')==r
 for e,v in samples:
  protected=run(c,e)
  for text,err in [('harmonic(2000)',SIZE),('q:=harmonic(10001)',LIMIT),('q:=binomial(1694,847)','Combination limit exceeded'),('q:=3^9999999','Integer power >32768 bits')]:
   calls.clear();r=run(c,text)
   assert r==(4,err,'') and not calls,(text,r,calls)
   assert run(c,'ans')==protected
  for text in ('harmonic(0)','harmonic(10000000)','sum(1/x,x,-5,7)'):
   assert run(c,text,True)[0]==4
   assert run(c,'ans')==protected
 print('PASS refusal and recovery across exponent bands, combination boundary, domain, 28 over-budget or invalid calls',flush=True)
def ui(path):
 c=Calc(path);q=next(k for k in c.sym if 'calc_ratio_preview'in k and 'formatBound'in k)
 for text,val in samples[:3]:
  e=text.encode();seed=b'E\t'+e+b'\t0\n'
  v=FatFs({H:snapshot(1,seed)});frames.clear()
  req,ch,hold=session(path,'UP F1 ENTER . . F3 F3 F3 ON SH ENTER ENTER . . F3 F3',v)
  assert req==[(e,0),(b'ans',0)]and not ch and not hold,(req,ch)
  assert frames[5]==frames[7]and frames[5]!=frames[6]
  lines=b'!\t'+e+b'\tResult too long - use ans\n!\tans\tResult too long - use ans\n'
  assert v.files['/calc_history.bak']==snapshot(2,seed+lines)
  for hitnum in (1,2):
   v=FatFs({H:snapshot(1,seed)});frames.clear()
   keys='4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
   req,ch,pause=session(path,keys,v,hold=3,skip=1,pause_at=(q,hitnum))
   assert req==[(b'43/47',0),(e,0),(b'ans',0)]and not ch and len(pause)==4 and pause[0]==pause[1],(text,hitnum,req,ch)
   lines=b'E\t43/47\t43/47\t0.914893617021\nE\tans\t43/47\t0.914893617021\n'
   assert v.files['/calc_history.bak']==snapshot(2,seed+lines)
  print('PASS F3 UI, exact history, ON during either bound and next answer:',text,flush=True)
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('groups',nargs='*')
 a=p.parse_args()
 for g in a.groups or ['boundaries','reuse','ui','widths']:globals()[g](a.elf)
