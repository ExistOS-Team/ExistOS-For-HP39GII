#!/usr/bin/env python3
"""Index/slice publication: cell fits, aggregate may not. Exercise both Giac modes."""
import argparse,gc
from pathlib import Path
from cas_series_tree import Calc,run,value,BAD,OLD,LONG,FatFs
from cas_harmonic import ref
H='harmonic(1000)'
def edits(path,legacy=False):
 count=0
 for py in (0,1):
  for matrix in (False,True):
   for plus in (False,True):
    name='M1' if matrix else 'l';initial='[[1,2],[3,4]]'if matrix else '[1,2]'
    first=name+('[0,0]' if matrix else '[0]');last=name+('[0,1]' if matrix else '[1]')
    c=Calc(path);value(c,'python_compat(%d)'%py,py);value(c,name+':='+initial,initial)
    prior=run(c,first+':='+H);assert prior[:2]==(5,LONG),(py,first,prior)
    # Replacing the same large cell must not charge the old value twice.
    assert run(c,first+':='+H)==prior
    old=run(c,'43/47')
    expr=last+('+='if plus else ':=')+H;r=run(c,expr);a=run(c,'ans')
    assert r==BAD and a==old,(expr,py,r,a)
    firstAfter=run(c,first);lastAfter=run(c,last)
    assert firstAfter[:2]==(5,LONG),(first,firstAfter)
    if legacy:assert lastAfter[:2]==(5,LONG),(expr,py,lastAfter)
    else:
     assert lastAfter[:2]==(0,'2'),(expr,py,lastAfter)
     assert run(c,last+':=harmonic(8)')[:2]==(5,LONG)
     value(c,last,ref(1,8))
    count+=1;print('WITNESS'if legacy else 'PASS','cell',expr,'python',py,flush=True);gc.collect()
  for name,initial,key in [('l','[1,2]','[0..1]'),('M1','[[1,2],[3,4]]','[0..1,0]'),('M1','[[1,2],[3,4]]','[0,0..1]')]:
   c=Calc(path);value(c,'python_compat(%d)'%py,py);value(c,name+':='+initial,initial)
   seed=run(c,'43/47');expr=name+key+':='+H;r=run(c,expr)
   assert r==BAD and run(c,'ans')==seed,(expr,py,r)
   if legacy:assert run(c,name)==OLD
   else:
    value(c,name,initial)
    test=run(c,name+key+':=harmonic(8)')
    assert test[0]==0 and str(ref(1,8))in test[1],(py,expr,test)
   print('WITNESS'if legacy else 'PASS','slice',expr,'python',py,flush=True);count+=1
 print('PASS',count,'size preflights; old mutation',legacy)
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('--legacy',action='store_true')
 a=p.parse_args();edits(a.elf,a.legacy)
