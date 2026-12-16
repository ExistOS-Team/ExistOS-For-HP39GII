"""Equation sheet: real ARM event loop, native frames, optional Calc and FatFs."""
from pathlib import Path
import argparse,hashlib
from keypad import run,KEYS
from fatfs import FatFs
q='7 ';m=q+'F1 ';x=m+'F1 ';p=x+'F1 '
CASES=[
    ('quadratic',q+'F5 F5','(-3)','-3'),
    ('positive',q+'F5 RIGHT F5','3','3'),
    ('repeat',q+'DOWN 2 DOWN 1 F5 F5','(-1)','-1'),
    ('complex',q+'DOWN 2 DOWN 5 F5 F5','(-1+2*i)','-1+2*i'),
    ('conjugate',q+'DOWN 2 DOWN 5 F5 F2 F5','(-1-2*i)','-1-2*i'),
    ('leading',q+'0 F5 1 F5 RIGHT F5','3','3'),
    ('cube',q+'F2 1 ENTER 0 ENTER NEG 1 ENTER 0 F5 F3 F5','0','0'),
    ('six',q+'F2 F2 F2 F2 1 ENTER 0 ENTER NEG 1 4 ENTER 0 ENTER 4 9 ENTER 0 ENTER NEG 3 6 F5 F2 F5','3','3'),
    ('matrix',m+'F5 F5','2','2'),
    ('matrix_y',m+'F2 F5 RIGHT F5','1','1'),
    ('matrix_t',m+'F2 F2 F5 LEFT F5','0','0'),
    ('singular',m+'DOWN RIGHT 1 F5 NEG 1 F5 F5','2','2'),
    ('radical',x+'X X2 MINUS 2 F5 F3 F5','1.4142135623731','1.41421356237'),
    ('plastic',x+'F5 F5','1.3247179572447','1.32471795724'),
    ('sin',x+'SIN X RP F5 F3 F3 F3 F5','0','0'),
    ('exp',x+'SH LN X RP MINUS 1 F5 F5','0','0'),
    ('pair',p+'F5 DOWN F5','1','1'),
    ('pair_entry',p+'X X2 PLUS VARS X2 EQ 5 DOWN X PLUS VARS EQ 3 F5 F5','2','2'),
    ('bad',x+'SIN X F5 X X2 MINUS 9 F5 RIGHT F5','3','3'),
    ('pole',x+'1 SLASH X F5 X MINUS 3 F5 F5','3','3'),
    ('range',x+'DOWN 4 F5 0 F5 F5','1.3247179572447','1.32471795724'),
    ('nested',x+'LP LP LP LP LP LP X MINUS 3 RP RP RP RP RP RP F5 F5','3','3'),
    ('depth',x+'LP '*10+'X MINUS 1 '+'RP '*10+'F5 X MINUS 3 F5 F5','3','3'),
    ('cursor',x+'X MINUS 8 LEFT RIGHT BS 3 F5 F5','3','3'),
    ('tiny',x+'X MINUS 0 DOT 0 0 0 0 0 1 F5 F5','1e-06',None),
    ('two_seed',p+'DOWN DOWN DOWN DOWN 1 DOWN 2 F5 F5','1','1'),
    ('no_real',q+'F2 F2 1 ENTER 0 ENTER 0 ENTER 0 ENTER 1 F5 NEG 1 F5 RIGHT F5','1','1'),
    ('cancel',x+'CANCEL X MINUS 3 F5 F5','3','3'),
    ('import','X X2 MINUS 9 SH F5 7 F1 F1 F2 F5 RIGHT F4 APPS ON SH RP','3','3'),
    ('copy','2 PLUS SH F5 7 F5 RIGHT F4 APPS SH RP','2+3','5'),
    ('symbolic',q+'F4 APPS SH RP','solve((1)*x^2+(-9),x)','list[-3,3]'),
    ('simultaneous',m+'F4 APPS SH RP','solve([(1)*x+(1)*y=(3),(1)*x+(-1)*y=(1)],[x,y])','list[[2,1]]'),
    ('numeric_cas',p+'F4 APPS SH RP','solve([x^2+y^2=5,x+y=3],[x,y])','list[[1,2],[2,1]]')
]
def check(elf,capture=None,which=None):
    KEYS.update(VARS=24,TAN=34,LN=35,LOG=36,EQ=48,POW=49,ALPHA=56)
    rows={}
    for name,keys,want,ans in CASES:
        if which and name not in which:continue
        vol=FatFs(); shots=[]; ticks=1
        def observe(c,key,fb):
            if key is None:return
            raw=bytes(c.u.mem_read(fb,128*127))
            if capture:capture(name,len(shots),key,raw)
            shots.append(hashlib.sha256(raw).hexdigest())
        def physical(key):
            nonlocal ticks
            ticks+=35
            if key=='CANCEL':return KEYS['F5']|0x10000,ticks,KEYS['ON']
            return ((KEYS[key]|0x10000) if key!='.' else None),ticks,None
        print('BEGIN',name,flush=True)
        run(elf,vol,keys+' ENTER . . HOME',desk=name not in ('copy','import'),observe=observe,
            physical=physical if name=='cancel' else None)
        raw=vol.files.get('/calc_history.txt',b'')
        prefix=b'E\t'+want.encode()+b'\t'
        assert raw.count(prefix)==1 and vol.writes==1,(name,want,raw)
        value=raw.split(prefix)[1].split(b'\n')[0].split(b'\t')[0].decode()
        assert value and (ans is None or value==ans),(name,value,ans)
        rows[name]={'history':raw.hex(),'screens':shots}
        print('PASS',name,len(shots),want,value,flush=True)
    return rows
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('tags',nargs='*')
    a=p.parse_args()
    check(a.elf,which=a.tags)
