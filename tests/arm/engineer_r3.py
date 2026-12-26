#!/usr/bin/env python3
"""Physical input regression for Engineer R3; no simulated state edits."""
from argparse import ArgumentParser
from pathlib import Path
import json,math
from keypad import run
from wrap_feedback import volume
from edition import png
from editor import replay

def cases():
    fc=1000/(2*math.pi)
    return [
        ("direct-full","6 5 9 UP F5","[1,1]"),
        ("direct-half","6 5 8 UP F5","[0,1]"),
        ("wave-edit-still-bit","6 5 3 F3 1 F5","[1,0,1,1,1,1,0,0]"),
        ("rc-gain","6 3 F4 1 F5",math.sqrt(.5)),
        ("rc-cutoff","6 3 F4 2 F5",fc),
        ("rc-db","6 3 F4 3 F5",-10*math.log10(2)),
        ("rc-phase","6 3 F4 4 F5",-45),
        ("rc-tau","6 3 F4 5 F5",.001),
        ("rc-size-R","6 2 2 DOWN 1 0 0 F5",fc/200),
        ("rc-size-C","6 2 F2 2 DOWN 1 0 0 F5",fc/200),
        ("rc-apply","6 2 2 DOWN 1 0 0 F4 F5",math.sqrt(.5)),
        ("e12-R","6 2 2 DOWN 1 0 0 F3 F5",.82),
        ("e12-C","6 2 F2 2 DOWN 1 0 0 F3 F5",.82),
        ("e12-toggle-back","6 2 2 DOWN 1 0 0 F3 F3 F5",fc/200),
        ("e12-apply-gain","6 2 2 DOWN 1 0 0 F3 F4 F5",1/math.hypot(1,2*math.pi*.82*2*.001*100)),
        ("e12-apply-fc","6 2 2 DOWN 1 0 0 F3 F4 F4 2 F5",fc/(.82*2)),
        ("e12-positive-deviation","6 2 2 DOWN 9 0 F3 F5",.82),
        ("e12-invalid-target","6 2 DOWN 0 F3 F5 F6 F6 F6 7","7"),
        ("rc-design-cancel","6 3 2 F6 2 5 DOWN 1 0 0 F6 3 F5",1/math.sqrt(5)),
        ("rc-design-zero","6 2 DOWN 0 F5 F6 F6 F6 7","7"),
        ("rc-dc-phase-reject","6 3 F2 DOWN DOWN 0 F4 4 F5 F6 F6 F6 F6 7","7"),
        ("removed-formula-key","6 F4 5 9 UP F5","[1,1]"),
    ]

def check(elf,out):
    captures=[]
    for lang,natural in ((0,False),(1,True)):
        for i,(name,keys,want) in enumerate(cases()):
            d=volume(lang,natural);direct=bool(i%2);frames=[]
            def observe(c,key,fb):
                if key is not None:frames.append(bytes(c.u.mem_read(fb,128*127)))
            run(elf,d,("" if direct else "SH F5 ")+keys+" ENTER . . HOME",
                settings=True,desk=direct,observe=observe)
            h=d.files.get("/calc_history.txt",b"").decode().splitlines()
            tag,expr,res,*_=h[-1].split("\t")
            assert tag=="E",(lang,name,h)
            if isinstance(want,str):assert expr==want,(lang,name,expr,want)
            else:assert math.isclose(float(expr.strip("()")),want,rel_tol=2e-7,abs_tol=2e-10),(lang,name,expr,want)
            print("PASS",lang,name,expr,res,flush=True)
        for name,keys in (("hub","6"),("rc-results","6 3 F4"),("rc-size-R","6 2"),("rc-size-C","6 2 F2"),("full","6 5 9"),("e12-neg","6 2 2 DOWN 1 0 0 F3"),("e12-pos","6 2 F2 2 DOWN 9 0 F3")):
            frames=[]
            def observe(c,key,fb):
                if key is not None:frames.append(bytes(c.u.mem_read(fb,128*127)))
            run(elf,volume(lang,natural),"SH F5 "+keys+" . HOME",settings=True,observe=observe)
            captures.append(frames[-1])
            print("CAPTURE",lang,name,flush=True)
    if out:png(out,captures,2,2)

def perf(baseline,candidate):
    # R3 already had number-key gate selection. Compare the previous
    # shortest route, not the old R2 four-step gate selection.
    old,_=replay(baseline,"SH F5 6 1 5",insns=True)
    new,_=replay(candidate,"SH F5 6 5 5",insns=True)
    result={}
    for name,ticks in (("old",old),("new",new)):
        selected=ticks[4:]
        result[name]=dict(keys=len(selected),instructions=sum(t.work for t in selected),pixels=sum(t.pixels for t in selected))
    print("PERF gate selection",json.dumps(result),flush=True)

if __name__=="__main__":
    p=ArgumentParser();p.add_argument("elf",type=Path);p.add_argument("--out",type=Path);p.add_argument("--baseline",type=Path)
    a=p.parse_args();check(a.elf,a.out)
    if a.baseline:perf(a.baseline,a.elf)
