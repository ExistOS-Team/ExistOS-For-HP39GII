"""Exclusive sampled-path instruction attribution for eight ordinary routines.
No host stopwatch; counter hooks include stubs, not device wait time.
"""
import argparse, collections, bisect, json, subprocess, struct, re
from pathlib import Path
from elftools.elf.elffile import ELFFile
from unicorn import UC_HOOK_CODE
import system_review_1222 as s
import contextlib, io
active=''
by={}; loaded={}
class Meter:
 def __init__(self,c):
    self.c=c; self.pc=collections.Counter(); self.saved=collections.Counter()
    self.p=type('P',(),{'reads':0,'faults':0})()
    def retire(u,a,sz,d):self.pc[a]+=1
    c.u.hook_add(UC_HOOK_CODE,retire);c.u.ctl_flush_tb()
    global latest;latest=self
 @property
 def i(self):return self.pc.total()
 @i.setter
 def i(self,v):
    assert v==0;by['desktop_init']=self.pc.copy();self.pc.clear()
 def marker(self):return self.i
 def since(self,m):return self.i-m
 def row(self):return dict(instructions=self.i,model_page_reads=0,model_faults=0)
def run(elf):
 global latest
 s.Cost=Meter
 for name,call in [('desktop_10keys',lambda:s.desk(elf)),('natural_fraction',lambda:s.calc(elf,'1 ABC 2 RIGHT PLUS 1 ABC 3 ENTER . .')),('history',lambda:s.calc(elf,'2 PLUS 3 ENTER . . 4 TIMES 5 ENTER . . UP DOWN')),('plot_2d',lambda:s.calc(elf,'SYMB ENTER ENTER DOWN X X2 ENTER . . PLOT . . RIGHT LEFT NUM DOWN UP')),('python',lambda:s.py(elf)),('plot_3d',lambda:s.surf(elf)),('maths_6',lambda:s.maths(elf))]:
    call();by[name]=latest.pc.copy()
def lookup(elf):
 with elf.open('rb') as f:
    ef=ELFFile(f); d={}
    for sym in ef.get_section_by_name('.symtab').iter_symbols():
        a=sym['st_value']&~1; z=sym['st_size']
        if sym['st_info']['type']=='STT_FUNC' and z and sym.name:
            if a not in d or z>d[a][0]:d[a]=(z,sym.name)
 starts=sorted(d);cache={}
 names=list(dict.fromkeys(n for siz,n in d.values()))
 pretty=dict(zip(names,subprocess.run(['c++filt'],input='\n'.join(names)+'\n',capture_output=True,text=True,check=True).stdout.splitlines()))
 def label(a):
    if a not in cache:
        j=bisect.bisect_right(starts,a)-1
        if j<0 or a>=starts[j]+d[starts[j]][0]:val='[unmapped or harness callback]'
        else:val=pretty.get(d[starts[j]][1],d[starts[j]][1])
        cache[a]=val
    return cache[a]
 return label
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path);p.add_argument('out',type=Path);a=p.parse_args()
 with contextlib.redirect_stdout(io.StringIO()):run(a.elf)
 lab=lookup(a.elf);results={};all_=collections.Counter()
 for name,pc in by.items():
    c=collections.Counter()
    for addr,n in pc.items():c[lab(addr)]+=n
    all_.update(c);results[name]=dict(c.most_common())
 results['ALL']=dict(all_.most_common())
 a.out.write_text(json.dumps(results,ensure_ascii=False,indent=2))
 for n,c in results.items():
    total=sum(c.values());print(n,total,[(f[:94],v,round(100*v/total,1)) for f,v in list(c.items())[:8]])
