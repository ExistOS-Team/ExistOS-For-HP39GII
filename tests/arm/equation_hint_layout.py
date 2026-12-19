"""Verify actual Calc top-bar label, font and room for short/long equation variables."""
import argparse
import json
from pathlib import Path
from struct import unpack

from edition import png
from fatfs import FatFs, snapshot
from fd import CFG, H
from keypad import run
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_SP


def observe(path, lang, stored, recall):
    labels=[]
    last=[]
    frames=[]
    history={'language': lang,'calc_natural': True,'calc_auto_solve': True}
    fs=FatFs({CFG:json.dumps(history).encode(), H:snapshot(1,f'E\t{stored}\t0\n'.encode())})
    def monitor(c,key,fb):
        if key is not None:
            labels.append(last[:]); last.clear()
            frames.append(bytes(c.u.mem_read(fb,128*127)))
            return
        sym=c.sym['_ZN10UI_Display13draw_text_rawEiihhsPKc'] & ~1
        # Exercise a realistic (longer than USB) battery caption.
        volts=c.sym['ll_get_bat_voltage'] & ~1
        c.u.hook_add(UC_HOOK_CODE,lambda u,*_:u.reg_write(UC_ARM_REG_R0,1250),
                     begin=volts,end=volts)
        def text(u,*_):
            x,y,size=(u.reg_read(UC_ARM_REG_R0+i) for i in (1,2,3))
            if not (0<=y<14): return
            ptr=unpack('<I',u.mem_read(u.reg_read(UC_ARM_REG_SP)+8,4))[0]
            val=bytes(u.mem_read(ptr,64)).split(b'\0')[0].decode('utf-8')
            last.append((x,y,size,val))
        c.u.hook_add(UC_HOOK_CODE,text,begin=sym,end=sym)
    run(path,fs,recall+' . HOME',settings=True,observe=monitor)
    index=len(recall.split())-1
    return labels[index],frames[index]


def check(elf,out=None,preview=False):
    scenarios=(
        ('x=2','UP F1','Solve x','求解 x'),
        ('longvarname=2','UP F1','Solve eq.','求解方程'),
        ('solve([x=2,y=3],[x,y])','UP SH F1','Solve x,y','求解 x,y'),
        ('solve([variablelonger=2,othervariable=3],[variablelonger,othervariable])',
         'UP SH F1','Solve pair','解方程组'),
    )
    cells=[]
    for lang in (0,1):
        for stored,route,en,zh in scenarios:
            labels,frame=observe(elf,lang,stored,route)
            val='\x1f'+zh if lang else en
            hits=[(x,y,size) for x,y,size,t in labels if t==val]
            if preview:
                print(lang,stored,labels)
                continue
            assert len(hits)==1,(lang,stored,val,labels)
            x,y,size=hits[0]
            assert (y,size)==((1,12) if lang else (3,8)),(stored,hits)
            width=sum(6 if ord(c)<128 else 12 for c in val.lstrip('\x1f'))
            battery=next(a[0] for a in labels if a[3]=='1.2V')
            assert x+width<=battery-4 and y+size<=13,(stored,hits,battery,labels)
            assert any(k!=255 for yy in range(y,y+size) for k in frame[yy*128+x//2:yy*128+(x+width)//2])
            cells.append(frame)
    if out and cells:
        out.mkdir(exist_ok=True,parents=True)
        png(out/'equation-hints-2x.png',cells,2,4)
    if not preview:
        print('PASS linked Calc EN/ZH short and long one/two-variable hints, 12px fit, clock and battery untouched')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--out',type=Path)
    p.add_argument('--preview',action='store_true',help=argparse.SUPPRESS)
    a=p.parse_args()
    check(a.elf,a.out,a.preview)
