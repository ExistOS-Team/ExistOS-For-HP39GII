"""Report normal ARM task/heap observations for an actual keyboard sequence.
No peak allocations inferred from end state; brk is sampled at yielded UI frames
and need not be live bytes. The pattern test reports only observed stack usage.
Usage: python3 lab_plot_resources.py ELF --route "tag=KEYS" [--route ...]
"""
import argparse,contextlib,io,re,json,hashlib
from pathlib import Path
from collections import Counter
from keypad import run
from fatfs import FatFs
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0
def probe(elf,route):
 volume=FatFs(); br=[]; mallocs=Counter(); frames=[]
 def obs(c,k,fb):
  if k is None:
   def atmalloc(u,*_):mallocs[u.reg_read(UC_ARM_REG_R0)]+=1
   a=c.sym['malloc']&~1
   c.u.hook_add(UC_HOOK_CODE,atmalloc,begin=a,end=a)
  else:
   p=c.read32(c.sym['heap'])
   if p:br.append(p-c.sym['__HEAP_START'])
   frames.append(bytes(c.u.mem_read(fb,16256)))
 out=io.StringIO()
 with contextlib.redirect_stdout(out):run(elf,volume,route+' HOME',observe=obs)
 m=re.search(r'stack bytes touched UI/worker (\d+) (\d+)',out.getvalue())
 assert m and br and frames and not volume.handles,(out.getvalue(),br)
 ui,worker=map(int,m.groups())
 return dict(frames=len(frames),max_sampled_brk=max(br),ui_stack_pattern=ui,worker_stack_pattern=worker,
             malloc_1k_plus={str(n):c for n,c in sorted(mallocs.items()) if n>=1024},
             largest_malloc_arg=max(mallocs,default=0),fs_writes=volume.writes,
             framebuffer_sha256=hashlib.sha256(b''.join(frames)).hexdigest())
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path);p.add_argument('--route',action='append',required=True)
 args=p.parse_args(); ans={}
 for r in args.route:
  n,keys=r.split('=',1);ans[n]=probe(args.elf,keys)
 print(json.dumps(ans,indent=2))
