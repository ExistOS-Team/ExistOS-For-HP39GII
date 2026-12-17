"""Linked UI_Task to first interactive desktop. FatFs API modeled, no wall-time."""
import hashlib, json
from pathlib import Path
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R1
from desktop_panel import Desktop, Volume, string
from vrom_workflow import Counter

class Meter(Counter):
    def __init__(self,c):
        super().__init__(c)
        self.instructions=0
        c.u.hook_add(UC_HOOK_CODE,self.ins,begin=0x100000,end=0x4fffff)
    def ins(self,*args):
        self.instructions+=1

class Trace(Volume):
    def call(self,u,addr,size,data):
        if self.functions[addr]=='f_open':
            self.calls.append(string(u,u.reg_read(UC_ARM_REG_R1)).decode())
        return super().call(u,addr,size,data)

def cfg(generation,mode,contrast=65):
    return json.dumps(dict(generation=generation,power_save=mode,contrast=contrast,
                language=0,enable_charge=False,enable_mem_swap=False,auto_start=0)).encode()

def run(elf):
    checked=[]
    root='/existos_config.'
    for case,files,mode in (
        ('empty',{},1),
        ('two-slots',{root+'json':cfg(7,'S'),root+'bak':cfg(8,'L')},2),
        ('bad-primary',{root+'json': b'{',root+'bak':cfg(8,'S')},1),
        ('legacy-recovery',{root+'tmp':cfg(0,'S')},1),
    ):
        fs=Trace(files=files)
        d=Desktop(elf,fs,Meter)
        assert fs.writes==0 and not fs.handles and d.power_modes[-1]==mode, (case,fs.writes,d.power_modes,fs.calls)
        m=d.counter
        digest=hashlib.sha256(d.panel).hexdigest()
        record=(case,fs.calls,fs.reads,fs.read_bytes,d.power_modes,d.boxes,digest)
        checked.append(record)
        print(elf.name,case,'instructions',m.instructions,'reads/faults/blocks',m.marker(),
              'file opens',fs.calls,'read calls/bytes',fs.reads,fs.read_bytes,
              'mode',d.power_modes,'lcd boxes',d.boxes,'frame',digest)
    return checked

if __name__=='__main__':
    import sys
    results=[run(Path(elf)) for elf in sys.argv[1:]]
    assert results and all(r==results[0] for r in results),results
    print('PASS identical boot frames, modes and storage order for all four scenarios')
