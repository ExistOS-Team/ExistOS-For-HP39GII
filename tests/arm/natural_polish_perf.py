#!/usr/bin/env python3
"""Measure linked natural edit instructions and LCD area (not wall time)."""
from pathlib import Path
import argparse, json
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP
from keypad import run, ENGINE, TEXT, word
from natural_keys import SETUP
from fd import KEYS, CFG, H, FatFs, snapshot

KEYS.update(ABC=26, POW=49)
CASES=(
    ('plain_caret', 'x+y+z+(123456789)+x-y-z', 'UP F1 SH LEFT', 'RIGHT '*19+'LEFT '*19),
    ('fraction_caret', '((123456)/(987654))+((314)/(159))+2', 'UP F1 SH LEFT', 'RIGHT '*23+'LEFT '*23),
    ('radical_caret', 'sqrt(((123456)/(987654)))+1', 'UP F1 SH LEFT', 'RIGHT '*21+'LEFT '*21),
    ('structure_caret','int(x^3,x,-1,1)+sum(x^2,x,1,10)', 'UP F1 SH LEFT','RIGHT '*23+'LEFT '*23),
    ('plain_taps',None,'1', 'PLUS 2 TIMES 3 MINUS 4 PLUS X MINUS 8 PLUS 3 '*3),
    ('fraction_taps',None,'1','ABC 2 DOWN 3 UP RIGHT PLUS 2 ABC 7 RIGHT PLUS 5 ABC 9'),
)

def profile(elf,seed,warm,keys):
    count=area=wire=callbacks=0
    stage=-len(warm.split())
    vol=FatFs({CFG:SETUP})
    if seed:vol.files[H]=snapshot(1,f'E\t{seed}\t0\n'.encode())
    def observe(c,key,fb):
        nonlocal stage
        if key is not None:
            stage += 1
            return
        u=c.u
        addr=ENGINE+0x7f00
        u.mem_write(addr,bytes.fromhex('1eff2fe1'))
        u.mem_write(TEXT+56,word(addr))
        def lcd(uc,pc,sz,_):
            nonlocal area,wire,callbacks
            if not 0<=stage<len(keys.split()):return
            _,x,y,r=[uc.reg_read(UC_ARM_REG_R0+i) for i in range(4)]
            b=c.read32(uc.reg_read(UC_ARM_REG_SP))
            assert 0<=x<=r<256 and 0<=y<=b<127
            area+=(r-x+1)*(b-y+1)
            wire+=(r//3-x//3+1)*3*(b-y+1)
            callbacks+=1
        total=len(keys.split())
        def insn(*_):
            nonlocal count
            if 0<=stage<total: count+=1
        u.hook_add(UC_HOOK_CODE,lcd,begin=addr,end=addr)
        u.hook_add(UC_HOOK_CODE,insn)
    run(elf,vol,f'{warm} {keys} HOME',settings=True,observe=observe)
    return (count,area,wire,callbacks)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path,nargs='+')
    p.add_argument('--out',type=Path)
    a=p.parse_args()
    rows={}
    for elf in a.elf:
        data={}
        for name,seed,warm,keys in CASES:
            data[name]=profile(elf,seed,warm,keys)
            print(elf,name,data[name],flush=True)
        rows[str(elf)]=data
    if a.out:a.out.write_text(json.dumps(rows,indent=2)+'\n')
