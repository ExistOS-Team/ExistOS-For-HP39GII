"""Verify application-owned optional scratch size/lifetime via the normal keypad/allocator path."""
from pathlib import Path
from argparse import ArgumentParser
from keypad import run
from wrap_feedback import volume
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0,UC_ARM_REG_LR
import hashlib
def check(elf,size=1104):
 print('image',hashlib.sha256(elf.read_bytes()).hexdigest())
 # Firmware normal memory allocation only. Count actual return pointers, not just requested size.
 for n,seq,expected in [
  ('old RC/digital', 'SH F5 6 5 F6 3 F6 F6 F6 HOME',0),
  ('two entries / exit', 'SH F5 6 1 F3 F2 F2 F2 F2 F2 F2 F6 F6 1 F6 F6 6 1 F6 F6 F6 HOME',2),
  ('result paste', 'SH F5 6 1 F5 3 F5 ENTER . . HOME',1),
  ('direct close', 'SH F5 6 1 F3 APPS HOME',1),
  ('query cancel/exit', 'SH F5 6 1 F3 SH F4 2 F6 F6 F6 F6 F6 HOME',1),
  ('query value paste', 'SH F5 6 1 F5 5 SH F4 2 F5 ENTER . . HOME',1),
 ]:
  allocations=[];released=[]; pending=[];hooks={}
  def observe(c,key,fb):
   if key is not None:return
   def allocate(u,*_):
    if u.reg_read(UC_ARM_REG_R0)!=size:return
    lr=u.reg_read(UC_ARM_REG_LR)&~1
    pending.append(lr)
    def ret(uc,*_):
     if lr in pending:
      pending.remove(lr);p=uc.reg_read(UC_ARM_REG_R0);assert p;allocations.append(p)
    if lr not in hooks:hooks[lr]=u.hook_add(UC_HOOK_CODE,ret,begin=lr,end=lr)
   def release(u,*_):
    p=u.reg_read(UC_ARM_REG_R0)
    if allocations.count(p)>released.count(p):released.append(p)
   for name,f in [('malloc',allocate),('free',release)]:
    pc=c.sym[name]&~1;c.u.hook_add(UC_HOOK_CODE,f,begin=pc,end=pc)
  run(elf,volume(0,False),seq,settings=True,observe=observe)
  assert not pending and len(allocations)==expected and sorted(allocations)==sorted(released),(n,allocations,released,pending)
  print('PASS',n,'scratch allocations',len(allocations),'frees',len(released),'bytes/request',size)
if __name__=='__main__':
 a=ArgumentParser();a.add_argument('elf',type=Path);a.add_argument('--bytes',type=int,default=1104);opts=a.parse_args();check(opts.elf,opts.bytes)
