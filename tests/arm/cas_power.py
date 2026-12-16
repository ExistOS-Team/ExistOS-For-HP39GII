"""ARM-only: full bounded integer power, independently checked limbs and writes.
Do not use the saturation or exhaustion cases on an older firmware.
"""
from numeric import Calc,begin,take,ENGINE
from pathlib import Path
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0 as R0, UC_ARM_REG_R1 as R1, UC_ARM_REG_R2 as R2, UC_ARM_REG_R3 as R3, UC_ARM_REG_LR as LR, UC_ARM_REG_SP as SP, UC_ARM_REG_PC as PC
import argparse, gc, random, struct
from fractions import Fraction
from fd import session, H
from fatfs import FatFs, PRIMARY, ALTERNATE, snapshot

def ev(c,e,dec=False):
 begin(c,e,dec);c.worker();return take(c)
def magnitude(u,p):
 n,cap,sign,ptr=struct.unpack('<4I', u.mem_read(p,16))
 assert n<=cap<=1290 and ptr and sign<=1,(n,cap,sign,ptr)
 if not n:return 0
 words=struct.unpack('<%dI'%n,u.mem_read(ptr,n*4))
 assert words[-1]and max(words)<1<<28
 return sum(d<<(28*i)for i,d in enumerate(words))*(-1 if sign else 1)
def integer(u,p):
 tag,value=struct.unpack('<II',u.mem_read(p,8))
 if tag&31==0:return value-(1<<32) if value>>31 else value
 if tag&31==2:return magnitude(u,value+4)
 return None
def hook(c,tag,fn):
 if isinstance(tag,int):a=tag&~1
 else:a=c.sym[tag]&~1
 c.u.hook_add(UC_HOOK_CODE,fn,tag,begin=a,end=a)
def watch(c,fail=0):
 pending=[];seen=set();calls=[];alloc=[];bad=[]
 def leave(u,pc,z,data):
  if not pending or pending[-1][-1]!=pc:return
  dst,x,e,addr=pending.pop()
  val=integer(u,dst)
  valid=val is not None
  if valid:
   assert abs(x)<=1 or e<=32768
   assert pow(x,e)==val,(x,e,val)
  else:bad.append((x,e))
  calls.append((x,e,None if not valid else val.bit_length()))
 def enter(u,pc,z,tag):
  if tag=='_malloc_r':
   if pending:
    alloc.append(u.reg_read(R1))
    if fail==len(alloc):
     u.reg_write(R0,0);u.reg_write(PC,u.reg_read(LR))
   return
  dst,ptr,mag,neg,e,site=(u.reg_read(R0), u.reg_read(R1),u.reg_read(R2),u.reg_read(R3),c.read32(u.reg_read(SP)),u.reg_read(LR)&~1)
  value=magnitude(u,ptr)if ptr else -mag if neg else mag
  pending.append((dst,value,e,site))
  if site not in seen:
   seen.add(site);hook(c,site,leave)
 hook(c,'_ZN4giacL16hp_integer_powerEPK6mp_intjbj',enter)
 hook(c,'_malloc_r',enter)
 c.u.ctl_flush_tb()
 return pending,calls,alloc,bad

LIMIT=(4,'Integer power >32768 bits','')
OOM=(4,'Integer out of memory','')
BASE=b'a\t3\n'
def fvalue(s):
 a,sep,b=s.partition('/')
 return Fraction(int(a),int(b)if sep else 1)

def generated():
 rng=random.Random(6139217)
 for x in [2,3,5,7,11,46340,46341,65535,65536,2147483647,2147483648,2147483649,(1<<28)-1,(1<<28)+1,1<<57,(1<<96)+17]:
  for e in [1,2,3,5,7,-1,-2,-3]:
   for sign in [-1,1]:
    yield '(%d)^(%d)'%(x*sign,e),Fraction(sign*x)**e
 for _ in range(180):
  x=rng.randint(-1982701,3322341)or 1
  y=rng.randint(1,9845)
  e=rng.randrange(-21,22) or 1
  yield '(%d/%d)^(%d)'%(x,y,e),Fraction(x,y)**e
 for x in [3,5,7,10,11,19,31,65537]:
  for e in [29,30,31,32,61,73,102,131,199,257,379]:
   if e*x.bit_length()>792:continue
   yield '%d^%d'%(x,e),Fraction(x)**e
def oracle(path):
 c=Calc(path)
 pending,calls,alloc,bad=watch(c)
 seen=0
 for e,exact in generated():
  r=ev(c,e)
  assert not bad and not pending and r[0]==0 and fvalue(r[1])==exact,(e,r,str(exact)[:70],bad)
  seen+=1
 for x,n in [(2,32767),(3,20674),(5,14112),(11,8728),(31,6575),(-2,32767),(-3,20673)]:
  assert pow(x,n).bit_length()<=32768
  r=ev(c,'irem(abs((%d)^%d),97)'%(x,n))
  assert not bad and not pending and r[:2]==(0,str(pow(abs(x),n,97))), (x,n,r)
  assert calls[-1]==(x,n,pow(x,n).bit_length()),calls[-1:]
 print('PASS signed rational powers',seen,'checked linked integer returns',len(calls),'max width',max(r[-1]for r in calls),'max allocation',max(alloc),flush=True)

def refusals(path):
 cases=['2^32768','3^20675','(-3)^20675','2^(-32768)','(3/2)^(-20675)','(3/2)^20675','a^=9999999','a:=2^9999999','a+=3^9999999','a:=[12,3^9999999]','a:=3^(-9999999)','2^268435456','3^268435457','2^2147483647','(-2)^(-2147483647)','a:=2^3^16','a:=(2^32)^100000','(2^1000)^10000','a:=(1/2)^2147483647','(3^9999999)%97','a:=1/(3^9999999)','3^9999999']
 for dec in (False,True):
  c=Calc(path,BASE)
  pending,calls,alloc,bad=watch(c)
  for e in cases:
   ref=ev(c,'43/47')
   r=ev(c,e,dec)
   assert r==LIMIT and ev(c,'ans')==ref and ev(c,'a')[1]=='3'and not pending,(e,dec,r,calls[-3:])
  assert not c.shutdown()
 print('PASS rejected exact/DEC requests, Ans and a',2*len(cases),flush=True)

def faults(path):
 n=0
 for expr in ['a:=2^80','a^=31','a:=(7^64)','a+=3^500','a:=[3,7^100]','a:=(2/3)^90','a:=3^-75','a:=(2147483647)^2','a:=(2^70+3)^5']:
  c=Calc(path,BASE);pending,calls,alloc,bad=watch(c)
  assert ev(c,expr)[0]==0 and alloc and not pending and not bad
  for fail in range(1,len(alloc)+1):
   c=Calc(path,BASE)
   ref=ev(c,'43/47')
   pend,ops,a,invalid=watch(c,fail)
   v=ev(c,expr)
   assert not pend and len(a)>=fail and invalid and v==OOM and ev(c,'ans')==ref and ev(c,'a')[1]=='3',(expr,fail,a,v)
   assert ev(c,'3^31')[1]==str(3**31) and c.shutdown() is None
   n+=1;gc.collect()
 print('PASS failed allocations preserved bindings and recovered',n,flush=True)

def cancel(path):
 c=Calc(path)
 sym=next(k for k in c.sym if k.startswith('_ZN10hp39_powerL7product'))
 assert not c.sym[sym]&1, 'expected a native ARM v5 kernel'
 del c;gc.collect()
 for expr,n in [(b'a^=17000',5),(b'a:=(-3)^9999',11),(b'a:=(5/3)^9999',17)]:
  slot=snapshot(4,BASE)
  v=FatFs({H:snapshot(1,b'E\t'+expr+b'\t0\n'),PRIMARY:slot})
  keys='4 3 SLASH 4 7 ENTER . . UP UP F1 ENTER F3 ON F3 . . ON SH ENTER ENTER . .'
  requests,changes,pause=session(path,keys,v,hold=3,skip=1,pause_at=(sym,n))
  assert requests==[(b'43/47',0),(expr,0),(b'ans',0)] and not changes,(expr,requests,changes)
  assert len(pause)==4 and v.files[PRIMARY]==slot and ALTERNATE not in v.files
  assert v.files['/calc_history.bak'].endswith(b'E\tans\t43/47\t0.914893617021\n')
  print('PASS ON with active F3',expr,n,flush=True)
  gc.collect()
def loop_stop(path):
 # Interrupt one native ARM multiply-accumulate well into the largest
 # power. The six high opcode bits select UMLAL (cond=always, no flags).
 for nth in (5100,50000,200000):
  c=Calc(path,BASE)
  ref=ev(c,'43/47')
  sym=next(k for k in c.sym if k.startswith('_ZN10hp39_powerL7product'))
  start=c.sym[sym]
  end=min(v&~1 for k,v in c.sym.items()if (v&~1)>start and not k.startswith(chr(36)))
  u=c.u
  mac=[p for p in range(start,end-3,4)if c.read32(p)&0xfff000f0==0xe0a00090]
  assert len(mac)==1,(sym,mac)
  seen=0
  def hook_at(uc,pc,size,_):
   nonlocal seen
   seen+=1
   if seen==nth:uc.emu_stop()
  begin(c,'a^=20674')
  h=u.hook_add(UC_HOOK_CODE,hook_at,begin=mac[0],end=mac[0])
  u.ctl_flush_tb()
  u.context_restore(c.saved)
  u.reg_write(R0,1)
  u.emu_start(u.reg_read(LR),c.sym['xQueueSemaphoreTake']&~1,timeout=20_000_000)
  assert seen==nth and u.reg_read(PC)==mac[0],(seen,nth)
  pending=u.context_save()
  u.hook_del(h)
  c.call(c.sym['_ZN10CalcEngine12abortCurrentEv'],ENGINE)
  u.context_restore(pending)
  c.worker(mac[0])
  assert take(c)[0]==2 and ev(c,'ans')==ref and ev(c,'a')[1]=='3'
  assert ev(c,'irem(3^400,107)')[1]==str(pow(3,400,107))
  assert c.shutdown() is None
  print('PASS cancellation at live ARM UMLAL',nth,flush=True)
  gc.collect()
def preserved(path,base):
 old=Calc(base)
 c=Calc(path)
 cases=['0^0','0^(-1)','0^200','1^2147483647','(-1)^2147483647','(-1)^2147483648','2^2147483648','3^(-2147483648)','2^1024','3^600','2^3800','(-2)^333','(2^90+3)^2','(2^32)^7','(3/7)^9','(-3/2)^(-7)','powmod(2,9999999,97)','(2%97)^35','(1+i)^7','sin(pi/2)^3','sqrt(2)^2','x^23','x^(-3)','expand((x+1)^6)','factor(x^6-1)','diff(x^23,x)','[[1,1],[1,0]]^20','[2,3]^4','(2.5)^7','2^(1/2)','3^(-1/2)','(-3)^(1/2)','sum(x^3,x,1,997)','log(2^75)','2^1024/2^1000']
 for dec in (False,True):
  for e in cases:
   a=ev(old,e,dec);b=ev(c,e,dec)
   assert a==b,(dec,e,a,b)
 print('PASS reference powers incl symbols, modular, complex and matrices',len(cases)*2,flush=True)
if __name__=='__main__':
 ap=argparse.ArgumentParser()
 ap.add_argument('elf',type=Path)
 ap.add_argument('--baseline',type=Path)
 ap.add_argument('--only',nargs='*',default=['oracle','refusals','faults','cancel','loop_stop','preserved'])
 a=ap.parse_args()
 for op in a.only:
  if op=='preserved':
   if a.baseline:preserved(a.elf,a.baseline)
  else:dict(oracle=oracle,refusals=refusals,faults=faults,cancel=cancel,loop_stop=loop_stop)[op](a.elf)
  gc.collect()
