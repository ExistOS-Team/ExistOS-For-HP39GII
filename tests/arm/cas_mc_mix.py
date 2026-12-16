#!/usr/bin/env python3
"""MC store journal + GCD refusal + HAM sharing. Only in-memory secondary snapshots."""
import sys,gc
from pathlib import Path
from cas_gcd_scope2 import Fault,Calc,E,F,ERR,ask,UC_HOOK_CODE
from cas_hamming import writes,same,archive,B,val
from fatfs import FatFs,PRIMARY,ALTERNATE,snapshot
from numeric import begin,take
K=b'M1\t[[1,2],[3,4]]\na\t3\nb\t[1,2,3]\n'
S=snapshot(4,K)
class Bound(Fault):
 def __init__(self,elf):
  self.volume=FatFs({PRIMARY:S});c=self.c=Calc(elf,volume=self.volume);self.live=False
  self.attach(c)
 def once(self,expr,label,dec=False):
  saved=ask(self.c,'43/47')
  self.trace=[];self.goal=label;self.stage='';self.hit=False;self.live=True
  begin(self.c,expr,dec);self.c.worker();result=take(self.c);self.live=False
  prev=ask(self.c,'ans')
  assert self.hit and result==ERR and prev==saved,(expr,label,self.trace,result,prev,saved)
  return result
def unchanged(c):
 for expr,expected in [('a',3),('b','[1,2,3]'),('M1','[[1,2],[3,4]]')]:val(c,expr,expected)
def run(path):
 z=Bound(path);c=z.c;count=0
 for expr in ['a:='+E,'a+='+E,'a*='+E,'b[0]+='+E,'M1[0,1]+='+E,'M1[1][1]:='+E,
              'a:='+F,'a+=1+'+E,'a+=hamdist(7,2^64+5)+'+E,'b[0]:='+E+'+hamdist(7,2^64+5)']:
  for tag in ['holder','digits','mp1','mp2','mp3']:
   z.once(expr,tag);unchanged(c);val(c,E,13);count+=1
 assert c.shutdown() is None and z.volume.writes==0 and z.volume.files[PRIMARY]==S
 print('PASS MC no dirty write',count,'refusals including compact compound, matrix, nested and HAM mix',flush=True)
 z=Bound(path);c=z.c
 z.once('a+=(b[0]:=7)+'+E,'mp1')
 val(c,'a',3);val(c,'b','[7,2,3]')
 after=K.replace(b'[1,2,3]',b'[7,2,3]')
 assert c.shutdown()==after
 assert z.volume.files[PRIMARY]==S and z.volume.files[ALTERNATE]==snapshot(5,after)
 fresh=Calc(path,volume=FatFs(z.volume.files));val(fresh,'b','[7,2,3]');val(fresh,'a',3)
 print('PASS an earlier successful store persists despite later failure; failed += refused',flush=True)
 for fault in ('ok','short','open'):
  z=Bound(path);c=z.c
  z.once('a+='+E,'mp3');val(c,'a+=hamdist(7,2^64+5)',5)
  val(c,'b[0]+='+E,'[14,2,3]')
  val(c,'M1[1,0]+=hamdist(2^64+5,2^60+1)','[[1,2],[6,4]]')
  if fault=='open':z.volume.fail_save=True
  if fault=='short':z.volume.short_write=27
  out=c.shutdown();assert z.volume.files[PRIMARY]==S
  expected=b'M1\t[[1,2],[6,4]]\na\t5\nb\t[14,2,3]\n'
  v=FatFs(z.volume.files);d=Calc(path,volume=v)
  if fault=='ok':
   assert out==expected and v.files[ALTERNATE]==snapshot(5,expected),(out,v.files)
   val(d,'M1','[[1,2],[6,4]]');val(d,'a',5);val(d,'b','[14,2,3]')
  else:
   assert out is None;unchanged(d)
  assert d.shutdown()is None and v.writes==0;gc.collect()
 print('PASS mixed success and failed saves preserve the appropriate snapshot',flush=True)
 v=FatFs();c=Calc(path,volume=v);writes(c)
 val(c,'z:=1',1);val(c,'z+=hamdist(7,b)',3);same(c,B)
 assert c.shutdown()==archive(B)
 fresh=Calc(path,volume=FatFs(v.files));same(fresh,B);val(fresh,'z',3)
 print('PASS alias read through compound assignment and restore',flush=True)
if __name__=='__main__':run(Path(sys.argv[1]))
