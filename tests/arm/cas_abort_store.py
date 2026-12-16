#!/usr/bin/env python3
"""Pause in an actual RHS, invoke ON, resume ARM. Observe evaluation and the next FatFs reopen."""
from cas_root_scope import *
from cas_exact import abort
from calc import ENGINE
SQ='_ZN4giac4sqrtERKNS_3genEPKNS_7contextE'
STO='_ZN4giac3stoERKNS_3genES2_bPKNS_7contextE'
def pause(c,e,s,h,dec=False):
 # Match only the requested linked symbol, not its Thumb trampoline.
 full=c.sym;assert s in full,s
 c.sym={k:v for k,v in full.items()if s not in k or s==k}
 try:abort(c,e,s,h,dec)
 finally:c.sym=full
def observe(elf,e,s,h,dec):
 v=FatFs({PRIMARY:SLOT})
 c=Calc(elf,volume=v)
 prior=ev(c,'43/47')
 pause(c,e,s,h,dec)
 ans=ev(c,'ans');assert ans==prior,(e,ans,prior)
 state=tuple(ev(c,x)[1] for x in ('q','b','l','M1','a','u'))
 assert ev(c,'7*9')[:2]==(0,'63')
 saved=c.shutdown()
 if saved is None:assert not v.writes and v.files[PRIMARY]==SLOT,(e,v.writes)
 else:assert v.files[ALTERNATE]==snapshot(5,saved),(e,saved)
 fresh=Calc(elf,volume=FatFs(v.files))
 restored=tuple(ev(fresh,x)[1]for x in ('q','b','l','M1','a','u'))
 assert state==restored,(e,state,restored)
 return state,saved
def cases(fused):
 s,h=('hp39_sqrt_integer',1)if fused else ('mp_sqrt',2)
 return [('q:=sqrt(a)',s,h),('q:=sqrt(a)',SQ,1),('u:=sqrt(a)',s,h),('q:=sqrt(81)',SQ,1),
         ('q:=gcd(2^126-1,2^63-1)','mp_gcd',1),('q:=comb(200,19)','_ZN4giac5_combERKNS_3genEPKNS_7contextE',1),
         ('q:=isprime(2147483647)','mp_prime_miller_rabin',1),
         ('q:=(l[0]:=7)+sqrt(a)',s,h),('[q,b]:=[sqrt(a),77]',s,h),('q:=(b:=sqrt(a))',s,h),
         ('q:=sqrt(a)+1',s,h),('q+=sqrt(a)',s,h),('l[0]+=sqrt(a)',s,h),('M1[1,0]:=sqrt(a)',s,h),
         ('q:=sqrt(a)',STO,1)]
def main(elf,strict=False,legacy=False,selected=None):
 c=Calc(elf);fused='hp39_sqrt_integer'in c.sym;del c
 initial=('19',str(B),'[1,2,3]','[[1,2],[3,4]]',str(A),'u')
 count=changed=proven=0
 for i,(e,s,h)in enumerate(cases(fused)):
  if selected and i not in selected:continue
  for dec in (False,True):
   try:
    state,saved=observe(elf,e,s,h,dec)
   except Exception as ex:
    print('UNREACHED',i,dec,e,repr(ex)[:157],flush=True)
    if strict or legacy:raise
    continue
   prev=i==7
   expected=initial[:2]+('[7,2,3]',)+initial[3:]if prev else initial
   before=DATA.replace(b'[1,2,3]',b'[7,2,3]')if prev else None
   ok=state==expected and saved==before
   if i!=14:
    changed+=int(not ok);count+=1
    if strict:assert ok,(i,dec,e,state,saved)
   if i==0 and legacy:
    assert state[0]==str(2**70+3) and saved and state[1:]==initial[1:],(i,dec,state,saved)
    proven+=1
   print('OBS',i,int(dec),e,'unchanged'if ok else str(state[:3]),'saved',int(saved is not None),'code 2; Ans and reopened state checked',flush=True)
   gc.collect()
 print('TOTAL before-commit',count,'changed',changed,'witness',proven,'fused',fused,flush=True)
if __name__=='__main__':
 ac=argparse.ArgumentParser();ac.add_argument('elf',type=Path);ac.add_argument('--strict',action='store_true');ac.add_argument('--legacy',action='store_true');ac.add_argument('--items',nargs='+',type=int)
 args=ac.parse_args();main(args.elf,args.strict,args.legacy,args.items)
