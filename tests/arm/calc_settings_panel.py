"""Datum settings/Eq overlays: linked UI with RTC ticks, 4-bpp and 1-bit evidence."""
import argparse
import json
from pathlib import Path

from fatfs import FatFs
from keypad import run, KEYS
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0
from edition import png

KEYS.update(ALPHA=56)
WIDTH_BYTES = 128
BODY = slice(14*WIDTH_BYTES, 112*WIDTH_BYTES)
SOFT = slice(112*WIDTH_BYTES, 127*WIDTH_BYTES)
TOP = slice(0, 14*WIDTH_BYTES)
INK = 1


def pixel(raw, x, y):
    byte = raw[y*WIDTH_BYTES+x//2]
    return byte >> 4 if x%2 == 0 else byte & 15


def view(path, seq, language=0):
    sec = 3600
    captures = []
    def observe(c, key, fb):
        nonlocal sec
        if key is None:
            contrast = c.sym['ll_disp_set_contrast']
            c.u.mem_write(contrast & ~1, bytes.fromhex('7047' if contrast & 1 else '1eff2fe1'))
            addr = c.sym['ll_rtc_get_sec'] & ~1
            thumb = c.sym['ll_rtc_get_sec'] & 1
            c.u.mem_write(addr, bytes.fromhex('7047' if thumb else '1eff2fe1'))
            c.u.hook_add(UC_HOOK_CODE, lambda u,*_: u.reg_write(UC_ARM_REG_R0,sec),
                         begin=addr, end=addr)
        else:
            captures.append((key,bytes(c.u.mem_read(fb,WIDTH_BYTES*127))))
            # Sixty seconds elapse per idle in this model so the rendered clock
            # actually advances a minute as well as exercising the 1Hz path.
            if key=='.':
                sec += 60
    fs = FatFs({'/existos_config.json': json.dumps({
        'language': language, 'calc_natural': True, 'calc_alpha_once': True
    }).encode()})
    run(path,fs,seq+' HOME',settings=True,observe=observe)
    assert [key for key,_ in captures]==seq.split()
    return [raw for _,raw in captures]


def box(raw):
    for x in range(7,249):
        assert pixel(raw,x,14)==INK and pixel(raw,x,111)==INK, x
    for y in range(15,111):
        assert pixel(raw,6,y)==INK and pixel(raw,249,y)==INK, y
    assert all(pixel(raw,x,27)==12 for x in range(7,249))


def test(path, out=None):
    atlas=[]
    for lang in (0,1):
        for start in ('.', 'SYMB .', 'NUM .', 'PLOT . .'):
            lead='SH HOME' if start=='.' else 'SH SYMB'
            seq=' F1 . . DOWN RIGHT . . F2 . . DOWN F5 . . F3 . . DOWN RIGHT . . F6'
            result=view(path,f'{start} {lead}{seq}',lang)[len(start.split())+2:]
            for pos, key in enumerate(seq.split()):
                if key!='F6':
                    box(result[pos])
                if key=='.' and seq.split()[pos-1]=='.':
                    assert result[pos][BODY]==result[pos-1][BODY], (lang,start,pos)
                    assert result[pos][SOFT]==result[pos-1][SOFT], (lang,start,pos)
                    assert (result[pos][TOP]!=result[pos-1][TOP])==(start=='.'), (lang,start,pos)
            if start=='.':
                atlas.extend(result[i] for i in (0,7,14))
        keys='X PLUS ALPHA 2 SH DOT 5 F5 F4 . . DOWN SH|UP . . F6'
        result=view(path,keys,lang)
        for raw in result[8:-1]:
            box(raw)
        assert result[10][BODY]==result[9][BODY] and result[10][TOP]!=result[9][TOP]
        rows=[y for y in range(14,127) if result[10][y*128:(y+1)*128]!=result[11][y*128:(y+1)*128]]
        assert rows and len(rows)<=30 and max(rows)-min(rows)<32
        assert all(28<=y<=110 for y in rows), rows
        assert result[10][BODY]==result[12][BODY]
        atlas.append(result[8])
    if out:
        out.mkdir(exist_ok=True,parents=True)
        png(out/'settings-1x.png',atlas,1,4)
        png(out/'settings-2x.png',atlas,2,4)
        threshold=bytes(((15 if x>>4>=8 else 0)<<4)|(15 if x&15>=8 else 0) for x in range(256))
        png(out/'settings-1-bit.png',[raw.translate(threshold) for raw in atlas],2,4)
    print('PASS EN/ZH Calc/SYMB/NUM/Plot settings borders, row changes, 1 Hz RTC redraws and Equation picker')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--out',type=Path)
    a=p.parse_args()
    test(a.elf,a.out)
