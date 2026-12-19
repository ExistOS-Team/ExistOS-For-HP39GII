"""Allocation failure, release and request sizes in the actual Calc mode key path."""
import argparse
from pathlib import Path
from elftools.elf.elffile import ELFFile
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_PC, UC_ARM_REG_LR
from fd import H,CFG,KEYS,FatFs
from keypad import run
from natural_keys import TOGGLE,SETUP

def check(elf):
    # A local lambda can contain the parent's name, and compilers move the
    # allocation within the body. Select the full linked function, not a
    # name substring or an old guessed length.
    with elf.open('rb') as stream:
        symtab=ELFFile(stream).get_section_by_name('.symtab')
        fn,=[s for s in symtab.iter_symbols()
             if (s.name=='_ZN12_GLOBAL__N_1L19setNaturalInputModeEPNS_9CalcStateEb'
                 and s['st_info']['type']=='STT_FUNC')]
        start=fn['st_value']&~1
        end=start+fn['st_size']
    assert end>start
    for pre,deny,keys,want in [
        (True,True,'6 ABC 3','6/3'),
        (False,True,'6 '+TOGGLE+' ABC 3','6/3'),
        (True,False,'6 '+(TOGGLE+' ')*10+'ABC 3','((6)/(3))'),
        (False,False,'6 ABC 3','6/3')]:
        live=set();sizes=[];retpoints=set();failed=[]
        def observe(c,key,fb):
            if key is not None:return
            sym,u=c.sym,c.u
            malloc=sym['malloc'] & ~1;free=sym['free'] & ~1
            def obtain(u,a,s,o):
                addr=u.reg_read(UC_ARM_REG_LR)
                # LR points inside the setting switch, independently of the veneer.
                if not (start<=(addr&~1)<end):return
                size=u.reg_read(UC_ARM_REG_R0);sizes.append(size)
                if deny:
                    failed.append(size);u.reg_write(UC_ARM_REG_R0,0);u.reg_write(UC_ARM_REG_PC,addr)
                    return
                pc=addr&~1
                if pc not in retpoints:
                    retpoints.add(pc)
                    def got(u,a,s,o):
                        ptr=u.reg_read(UC_ARM_REG_R0)
                        assert ptr and ptr not in live
                        live.add(ptr)
                    u.hook_add(UC_HOOK_CODE,got,begin=pc,end=pc)
            def release(u,a,s,o):
                ptr=u.reg_read(UC_ARM_REG_R0)
                if ptr in live:live.remove(ptr)
            u.hook_add(UC_HOOK_CODE,obtain,begin=malloc,end=malloc)
            u.hook_add(UC_HOOK_CODE,release,begin=free,end=free)
        vol=FatFs({CFG:SETUP} if pre else {})
        run(elf,vol,keys+' ENTER . . HOME',settings=True,observe=observe)
        assert ('E\t'+want+'\t2').encode() in vol.files.get(H,b''),(keys,vol.files,sizes)
        assert not live,(keys,live)
        assert all(n==532 for n in sizes),(keys,sizes)
        if deny:assert len(failed)==1
        elif pre:assert len(sizes)==6
        else:assert not sizes
        print('PASS pre/deny',pre,deny,'workspace malloc bytes',sizes)
if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);check(p.parse_args().elf)
