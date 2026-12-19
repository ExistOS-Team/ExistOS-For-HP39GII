#!/usr/bin/env python3
"""Physical LEFT/RIGHT, VIEWS and SHIFT arrows for Calc templates."""
from argparse import ArgumentParser
from pathlib import Path
import json
from fd import CFG, H, KEYS, FatFs, frames, session, snapshot
from edition import png

KEYS.update(ABC=26,POW=49)


def replay(elf,natural,keys,seed=None):
    cfg=dict(calc_natural=natural,calc_auto_solve=False,language=int(natural),power_save="S")
    v=FatFs({CFG:json.dumps(cfg).encode()})
    if seed is not None:
        v.files[H]=snapshot(1,f"E\t{seed}\t0\n".encode())
    start=len(frames)
    request,_,_=session(elf,keys+" ENTER . .",v)
    files=[v.files.get(p,b"") for p in (H,"/calc_history.bak","/history5.txt","/history5.bak")]
    latest=max(files,key=lambda b:int(b.split()[1],16) if b.startswith(b"#Calc1 ") else 0)
    history=latest.splitlines()[-1].decode().split("\t") if latest else None
    return [r[0].decode() for r in request],history,frames[start:]


def check(elf,out=None,old=None):
    photos=[]
    for nat in (False,True):
        def trial(keys,raw,result=None,seed=None):
            request,history,t=replay(elf,nat,keys,seed)
            assert request==([raw] if raw is not None else []),(nat,keys,request,history,raw)
            if result is not None:
                assert history[:3]==["E",raw,result],(nat,keys,history)
            return t

        # A single Right after the body, then +1 outside the template.
        keys="F1 1 X X2 RIGHT PLUS 1"
        t=trial(keys,"diff(x^2,x)+1","2*x+1")
        photos.extend((t[3],t[4],t[6],t[-1]))
        if old:
            earlier,_,_=replay(old,nat,keys)
            assert earlier!=["diff(x^2,x)+1"],(nat,earlier)
        side="LEFT" if nat else "RIGHT LEFT"
        t=trial(f"F1 1 X X2 {side} 2 RIGHT PLUS 1","diff(x^2,x,2)+1","3")
        photos.extend((t[5],t[6],t[-1]))
        keys=("F1 1 X X2 LEFT 2 RIGHT LEFT SH DOWN SH DOWN BS 1" if nat else
              "F1 1 X X2 RIGHT LEFT 2 RIGHT LEFT BS 1 RIGHT")
        trial(keys,"diff(x^2,x,1)","2*x")
        trial("1 PLUS F1 1 SH X2 9 RIGHT RIGHT PLUS 1",
              "1+diff(sqrt(9),x)+1","2")
        resume="UP F1 LEFT SH DOWN SH DOWN BS 1" if nat else "UP F1 LEFT BS 1 RIGHT"
        trial(resume,"diff(x^3,x,1)","3*x^2",seed="diff(x^3,x,2)")
        explicit="VIEWS" if nat else "VIEWS VIEWS"
        trial(f"F1 1 X X2 {explicit} 2","diff(x^2,x,2)","2")
        explicit="SH DOWN" if nat else "SH DOWN SH DOWN"
        trial(f"F1 1 X X2 {explicit} 2","diff(x^2,x,2)","2")

        # A required blank still blocks submission; raw copied/recalled
        # optional blanks are not silently normalized into a new overload.
        trial("UP F1",None,seed="diff(x,,2)")
        # A Right from the body must visit a genuinely missing variable.
        reach="RIGHT "* (3 if nat else 7)
        trial("UP F1 SH LEFT "+reach+"X","diff(x,x,2)","0",seed="diff(x,,2)")
        trial("UP F1",None,seed="diff(x,x,)")
        trial("F1 2 X RIGHT RIGHT RIGHT PLUS 1","int(x,x)+1","1/2*x^2+1")
        trial(f"F1 2 X {explicit} 0 SH DOWN 2","int(x,x,0,2)","2")
        trial(f"F1 2 X {explicit} 0 RIGHT",None)
        trial("F1 7 X RIGHT RIGHT RIGHT RIGHT RIGHT PLUS 3","limit(x,x,0)+3","3")
        trial("F2 2 2 RIGHT PLUS 3","round(2)+3","5")
        side="LEFT" if nat else "RIGHT RIGHT RIGHT"
        trial(f"SH PLUS X {side} 1 RIGHT 3","sum(x,x,1,3)","6")
        trial("SH X2 9 RIGHT PLUS 1","sqrt(9)+1","4")
        trial("2 POW 3 RIGHT PLUS 1","2^(3)+1" if nat else "2^3+1","9")
        if nat:
            trial("2 ABC 4 RIGHT PLUS 1","((2)/(4))+1","3/2")
    if out:
        out.parent.mkdir(parents=True,exist_ok=True)
        png(out,photos,1,7)
    print("PASS derivative exits on Right, Left reaches optional order, explicit navigation and required bounds remain")


if __name__=="__main__":
    p=ArgumentParser(description=__doc__)
    p.add_argument("elf",type=Path)
    p.add_argument("--old-elf",type=Path)
    p.add_argument("--out",type=Path)
    a=p.parse_args();check(a.elf,a.out,a.old_elf)
