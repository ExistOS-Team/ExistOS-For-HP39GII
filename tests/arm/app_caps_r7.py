"""Printed desktop SHIFT+7/4/1/0 route through the real desktop and workers."""
import argparse
from pathlib import Path
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1
from desktop_panel import Desktop, Volume
from keypad import run,KEYS
from fatfs import FatFs,PRIMARY,snapshot
def check(elf):
    KEYS.update(SH=64)
    start=snapshot(2,b'L1\t[2,4,6]\nM1\t[[1,2],[3,4]]\n')
    for direct,route,changes in [
        ('7','ENTER . SH BS 8 F5 . F6 HOME',b'L1\t[8,4,6]'),
        ('4','ENTER . SH BS 9 F5 . F6 HOME',b'M1\t[[9,2],[3,4]]'),
    ]:
        def play(short):
            v=FatFs({PRIMARY:start});frames=[]
            run(elf,v,('. . . ' if short else '. SH '+direct+' . ')+route,
                desk=direct if short else False,start_shift=short,
                observe=lambda c,k,fb: frames.append(bytes(c.u.mem_read(fb,128*127))) if k is not None else None)
            return v,frames
        a,x=play(True);b,y=play(False)
        assert a.writes==b.writes==1 and a.files==b.files,(direct,a.writes,b.writes,a.files,b.files)
        assert changes in a.committed and x[-3:]==y[-3:],(direct,a.committed)
        print('PASS direct catalog',direct,a.committed,flush=True)
    d=Desktop(elf,Volume({b'/':[(b'note.txt',4,False)]},{b'/note.txt':b'text'}))
    d.tick('HOME')
    py=[]
    a=d.sym['_Z12RunPythonAppP10UI_DisplayPKc']
    d.u.mem_write(a&~1,bytes.fromhex('7047' if a&1 else '1eff2fe1'))
    def entered(u,*_):
        assert u.reg_read(UC_ARM_REG_R1)==0
        py.append(1);u.reg_write(UC_ARM_REG_R0,0)
    d.u.hook_add(UC_HOOK_CODE,entered,begin=a&~1,end=a&~1);d.u.ctl_flush_tb()
    assert d.verify('SH 1')==d.verify('2')
    assert len(py)==2 and d.num('curPage')==0
    f=d.verify('SH 0')
    assert d.num('curPage')==1 and d.text('fm_path_buf')==b'/'
    d.verify('HOME');assert d.verify('F2')==f
    assert not d.volume.writes
    print('PASS PRGM and Notes match Python and Files desktop entries',flush=True)
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('elf',type=Path)
    x=p.parse_args();check(x.elf)
