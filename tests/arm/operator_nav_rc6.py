#!/usr/bin/env python3
"""Physical role navigation. Exact Giac bytes, guards, and LCD captures."""
import argparse
from pathlib import Path
from edition import png
from fd import KEYS
from template_nav_rc4 import replay

KEYS.update(COMMA=48)


def check(elf, old=None, out=None):
    pictures=[]
    for natural in (False,True):
        def trial(keys, raw, answer=None, seed=None):
            req,hist,frames=replay(elf,natural,keys,seed)
            assert req==([raw] if raw is not None else []),(natural,keys,req,hist)
            if answer is not None:
                assert hist[:3]==["E",raw,answer],(keys,hist)
            return frames

        # Right follows the ordinary continuation after the whole operator.
        route="F1 2 X RIGHT PLUS 1"
        f=trial(route,"int(x,x)+1","1/2*x^2+1")
        pictures.extend(f[i] for i in (2,3,5))
        if old:
            request,_,_=replay(old,natural,route)
            assert request!=["int(x,x)+1"],(natural,request)
        trial("F1 2 X RIGHT RIGHT PLUS 1","int(x,x)+1","1/2*x^2+1")
        down="SH DOWN" if natural else "SH DOWN SH DOWN"
        f=trial(f"F1 2 X {down} SH UP RIGHT PLUS 1","int(x,x)+1","1/2*x^2+1")
        pictures.extend(f[i] for i in (len(down.split())+4,len(down.split())+5))
        side="LEFT" if natural else "RIGHT LEFT"
        f=trial(f"F1 2 X {side} 0 RIGHT 2","int(x,x,0,2)","2")
        pictures.extend(f[i] for i in (len(side.split())+2,len(side.split())+4,len(side.split())+5))
        trial(f"F1 2 X {side} 0 RIGHT",None)
        trial(f"F1 2 X {side} 0 SH DOWN 2","int(x,x,0,2)","2")
        trial("F1 7 X RIGHT PLUS 3","limit(x,x,0)+3","3")
        trial(f"F1 7 X {side} BS 2","limit(x,x,2)","2")
        trial(f"F1 1 X X2 {side} 2","diff(x^2,x,2)","2")

        # Leaving a template does not validate its blank required bounds.
        trial("SH PLUS X RIGHT PLUS 1",None)
        side="LEFT" if natural else "RIGHT RIGHT RIGHT"
        trial(f"SH PLUS X {side} 1 RIGHT 3","sum(x,x,1,3)","6")
        first="RIGHT RIGHT" if natural else "RIGHT "*9
        start=f"UP F1 SH LEFT {first} "
        trial(start+"RIGHT PLUS 1",None,seed="product(x,x,,)")
        side="SH DOWN 2 SH DOWN" if natural else "RIGHT RIGHT RIGHT 2 RIGHT"
        trial(start+side+" 4","product(x,x,2,4)","24",seed="product(x,x,,)")
        # Ordinary applications, quoted/recalled tokens and collection
        # brackets must not acquire a special calculus-arrow binding.
        trial("UP F1 LEFT LEFT 3",'"int(x,x,3)"','"int(x,x,3)"',seed='"int(x,x,)"')
        comb_reach="RIGHT "* (3 if natural else 7)
        trial("UP F1 SH LEFT "+comb_reach+"1","comb(5,12)",seed="comb(5,2)")

        if natural:
            # Non-order derivative overload never jumps to a hidden field.
            trial("UP F1 SH LEFT "+"RIGHT "*6+"LEFT 1","diff(1x,x,y)",seed="diff(x,x,y)")
            trial("F1 2 X LEFT 0 RIGHT 2","int(x,x,0,2)","2")
            trial("F1 2 X DOWN 0 RIGHT 2","int(x,x,0,2)","2")
            trial("F1 2 X UP 2 LEFT LEFT 0","int(x,x,0,2)","2")
            trial("F1 2 X LEFT LEFT 1 PLUS","int(1+x,x)")
            trial("F1 2 SH X2 9 LEFT 2 RIGHT RIGHT RIGHT PLUS 1","int(sqrt(29),x)+1")
            trial("F1 7 X LEFT BS 2","limit(x,x,2)","2")
            trial("F1 7 X DOWN BS 2","limit(x,x,2)","2")
            trial("F1 1 X X2 LEFT 2","diff(x^2,x,2)","2")
            trial("SH PLUS X DOWN 1 RIGHT 3","sum(x,x,1,3)","6")
            trial("2 ABC 4 RIGHT PLUS 1","((2)/(4))+1","3/2")
        else:
            trial("UP F1 SH LEFT "+"RIGHT "*7+"3","diff(x,3x,2)",seed="diff(x,x,2)")
            # At the linear body's tail, Left can still edit its final
            # literal rather than jumping to the geometrical (unseen) side.
            trial("F1 2 2 LEFT 1 RIGHT RIGHT PLUS 1","int(12,x)+1","12*x+1")
        trial("SH X2 9 RIGHT PLUS 1","sqrt(9)+1","4")
        trial("2 POW 3 RIGHT PLUS 1","2^(3)+1" if natural else "2^3+1","9")
    if out:
        out.parent.mkdir(parents=True,exist_ok=True)
        png(out,pictures,1,8)
    print("PASS structural direction on integral/sum/product/limit/derivative; required fields, plain text and ordinary structures stay editable")


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("elf",type=Path)
    p.add_argument("--old-elf",type=Path)
    p.add_argument("--out",type=Path)
    a=p.parse_args();check(a.elf,a.old_elf,a.out)
