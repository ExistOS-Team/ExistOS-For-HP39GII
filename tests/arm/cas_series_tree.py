#!/usr/bin/env python3
"""H7 ARM direct, compound and nested store budget; user commit is not transactional."""
import argparse, gc
from pathlib import Path
from cas_harmonic import Calc,run,ref,value,big,LONG,SIZE,LIMIT
from fatfs import FatFs,PRIMARY,ALTERNATE,snapshot
from cas_abort_store import pause
K=b'M1\t[[1,2],[3,4]]\nl\t[1,2,3]\nq\t19\nr\t29\n'
S=snapshot(4,K)
BAD=(4,SIZE,'')
OLD=(5,'Result too large','')
cases=('harmonic(2000)+1','[harmonic(2000)]','q:=harmonic(2000)','q:=harmonic(2,1000)',
       'q:=harmonic(2000)+1','q:=Psi(2001)','q:=[7,harmonic(2,1000)]','[q,r]:=[17,harmonic(2000)]',
       'l[0]:=harmonic(2000)','q+=harmonic(2000)','l[0]+=harmonic(2000)','q*=harmonic(2000)',
       'M1[0,1]:=harmonic(2000)','M1[1,1]+=harmonic(2000)','q:=(r:=harmonic(2000))',
       'q:=harmonic(1000)*harmonic(2,500)','q:=[harmonic(1000),harmonic(1000)]')
def state(c,q=19,l='[1,2,3]'):
 for e,v in [('q',q),('r',29),('M1','[[1,2],[3,4]]'),('l',l)]:value(c,e,v)
def old(path):
 for e in cases[:12]:
  v=FatFs({PRIMARY:S});c=Calc(path,volume=v)
  old=run(c,'43/47');y=run(c,e);ans=run(c,'ans')
  q,r,l=(run(c,j)for j in ('q','r','l'))
  assert y==OLD and ans[:2]==(4,'undef'),(e,y,ans)
  if e.startswith('q'):assert q==OLD,(e,q)
  if e.startswith('l'):assert l==OLD,(e,l)
  if e.startswith('[q'):assert q[1]=='17' and r==OLD,(e,q,r)
  saved=c.shutdown()
  print('WITNESS',e,y[:2],ans[:2],'q/r/l',q[0],r[0],l[0],'writes',v.writes,'save',saved,flush=True)
  assert v.files[PRIMARY]==S
  gc.collect()
 print('PASS observed 12 non-transactional oversize trees on previous H6')
def guard(path):
 v=FatFs({PRIMARY:S});c=Calc(path,volume=v)
 for e in cases:
  initial=run(c,'43/47');res=run(c,e);ans=run(c,'ans')
  assert res==BAD and ans==initial,(e,res,ans)
  state(c);value(c,'harmonic(8)',ref(1,8));print('PASS uncommitted',e,flush=True)
 for e,issue in [
   ('q:=harmonic(10001)',LIMIT),('q+=harmonic(10001)',LIMIT),('l[0]+=harmonic(10001)',LIMIT),
   ('q:=comb(1694,847)','Combination limit exceeded'),('q:=3^9999999','Integer power >32768 bits'),
   ('q:=300!','Factorial size limit (n <= 254)')]:
  initial=run(c,'43/47');res=run(c,e);ans=run(c,'ans')
  assert res==(4,issue,'') and ans==initial,(e,res,ans)
  state(c)
 mark=next(k for k in c.sym if 'hp39series4Pair'in k and 'append'in k)
 for e in ['q:=harmonic(2000)','q+=harmonic(1000)','l[0]+=harmonic(1000)','M1[0,1]:=harmonic(1000)']:
  initial=run(c,'43/47');pause(c,e,mark,4);assert run(c,'ans')==initial;state(c)
 assert c.shutdown()is None and v.writes==0 and v.files[PRIMARY]==S
 d=Calc(path,volume=FatFs(v.files));state(d);assert d.shutdown() is None
 print('PASS',len(cases),'series commits refused, 6 separate arithmetic errors, 4 ON before store, clean reopen',flush=True)
def projection(path):
 c=Calc(path);h=ref(1,2000)
 for f,v in [('numer',h.numerator),('denom',h.denominator)]:
  e='r:='+f+'(harmonic(2000))'
  assert run(c,e)[:2]==(5,LONG)
  assert big(c,'ans',v)==1 and big(c,'r',v)==1
 value(c,'q:=harmonic(2000)-harmonic(2000)',0)
 value(c,'z:=irem(numer(harmonic(2000)),97)',h.numerator%97)
 value(c,'q+=harmonic(8)',ref(1,8))
 print('PASS valid exact projections and cancellation with large private intermediates',flush=True)
def mixed(path):
 for fault in ('ok','short','open'):
  v=FatFs({PRIMARY:S});c=Calc(path,volume=v);initial=run(c,'43/47')
  r=run(c,'q:=(l[0]:=7)+harmonic(2000)')
  assert r==BAD and run(c,'ans')==initial,(r,run(c,'ans'))
  state(c,l='[7,2,3]');value(c,'q+=4',23)
  if fault=='short':v.short_write=28
  if fault=='open':v.fail_save=True
  saved=c.shutdown();want=K.replace(b'[1,2,3]',b'[7,2,3]').replace(b'q\t19',b'q\t23')
  assert v.files[PRIMARY]==S
  n=FatFs(v.files);d=Calc(path,volume=n)
  if fault=='ok':
   assert saved==want and n.files[ALTERNATE]==snapshot(5,want),(saved,want)
   state(d,q=23,l='[7,2,3]')
  else:assert saved is None;state(d)
  assert d.shutdown()is None and not n.writes
  print('PASS earlier write retained, rejected store not committed, valid retry and',fault,'save/reopen',flush=True)
  gc.collect()
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('tests',nargs='*')
 a=p.parse_args()
 for name in a.tests or ['guard','projection','mixed']:globals()[name](a.elf)
