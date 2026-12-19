"""Real template keys: blank optional fields, explicit bounds, errors and raw drafts."""
from argparse import ArgumentParser
from pathlib import Path
from fd import session, CFG, H, KEYS, FatFs, snapshot, frames
from numeric import Calc
from edition import png
import json

KEYS.update(COMMA=48,ABC=26,POW=49)

def check(elf,out=None):
    pics=[]
    for natural in (False,True):
        cfg=json.dumps(dict(power_save='S',language=0,calc_natural=natural,calc_auto_solve=False)).encode()
        lo=' SH DOWN' if natural else ' SH DOWN SH DOWN'
        hi=lo+' SH DOWN'
        direction=' SH DOWN' if natural else ' SH DOWN SH DOWN SH DOWN'
        def trial(keys, want, result=None,seed=None,end=' ENTER . .'):
            volume=FatFs({CFG:cfg})
            if seed:
                volume.files[H]=snapshot(1,('E\t'+seed+'\t0\n').encode())
            req,_,_=session(elf,keys+end,volume)
            assert [x[0].decode() for x in req]==want,(natural,keys,req,want)
            if result:
                row=volume.files[H].splitlines()[-1].split(b'\t')
                assert row[2].decode()==result,(keys,row,result)
        trial('F1 2 X',['int(x,x)'],'1/2*x^2')
        trial('F1 2 X'+lo+' 0 SH DOWN 2',['int(x,x,0,2)'],'2')
        trial('F1 2 X'+lo+' 2 SH DOWN 0',['int(x,x,2,0)'],'-2')
        trial('F1 2 X'+lo+' 0',[])
        trial('F1 2 X'+hi+' 2',[])
        trial('F1 2 X'+lo+' 0 ENTER 2',['int(x,x,0,2)'],'2')
        trial('F1 2',[])
        trial('F1 1 X X2',['diff(x^2,x)'],'2*x')
        trial('F1 1 X X2'+lo+' 2',['diff(x^2,x,2)'],'2')
        trial('F1 7 X',['limit(x,x,0)'],'0')
        trial('F1 7 X'+direction+' 1',['limit(x,x,0,1)'],'0')
        trial('F2 2 2 SLASH 3',['round(2/3)'],'1')
        trial('F2 2 2 SLASH 3 SH DOWN 1',['round(2/3,1)'],'0.7')
        for raw in ('int(x,x,,)','int(x,x,0,)','integrate(x,x,,)','diff(x,x,)','limit(x,x,0,)','f(x,,)','round(1,)','sum(x,x,,)'):
            trial('UP F1',[],seed=raw)
        trial('1 PLUS F1 2 X',['1+int(x,x)'],'1/2*x^2+1')
        trial('LP F1 2 X',['(int(x,x))'],'1/2*x^2')
        trial('F1 2 X SH LP ON SH RP',[])  # Copy preserves literal bytes but not template scaffolding.
        trial('F1 2 X SH VIEWS SH VIEWS',['int(x,x)'],'1/2*x^2')

        trial('F1 2 X ENTER . . 1 ENTER',['int(x,x)','1'])
        # SYMB slot 2 saves only the actual Giac formula, not UI punctuation.
        trial('SYMB DOWN ENTER MATH RIGHT DOWN F5 X F5 . . ENTER SH LP F6 APPS SH RP',['int(x,x)'],'1/2*x^2')
        if out:
            for lang in (0,1):
                v=FatFs({CFG:json.dumps(dict(power_save='S',language=lang,calc_natural=natural,calc_auto_solve=False)).encode()})
                start=len(frames)
                req,_,_=session(elf,'F1 RIGHT . 2 X'+lo+' 0 ENTER 2 ENTER . .',v)
                assert [item[0] for item in req]==[b'int(x,x,0,2)'],(lang,natural,req)
                t=frames[start:]
                assert len(t)>=13
                pics.extend(t[j] for j in (1,4,-6,-5,-1))
    c=Calc(elf)
    assert c.evaluate('int(x,x,,)').lower() not in ('1/2*x^2','2')
    assert c.evaluate('int(x,x,0,)').lower() not in ('1/2*x^2','2')
    if out:
        out.mkdir(parents=True,exist_ok=True)
        png(out/'optional-fields-1x.png',pics,1,5)
        png(out/'optional-fields-2x.png',pics,2,5)
        bw=bytes(((15 if i>>4>=8 else 0)<<4)|(15 if i&15>=8 else 0) for i in range(256))
        png(out/'optional-fields-1bit.png',[f.translate(bw) for f in pics],2,5)
    print('PASS optional template tags, explicit bounds, partial rejection/repair, raw input, SYMB copy, Linear/Natural')
if __name__=='__main__':
    p=ArgumentParser(description=__doc__);p.add_argument('elf',type=Path);p.add_argument('--out',type=Path);a=p.parse_args();check(a.elf,a.out)
