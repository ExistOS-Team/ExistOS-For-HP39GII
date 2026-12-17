#!/usr/bin/env python3
"""Matched ARM Calc worker polynomial-list gate; not hardware timings."""
import argparse
from pathlib import Path

from cas_release import counts

# Direct outputs (small enough to retain a full stored list), with shifts,
# decreasing intervals, negative step and a single-point interval.
TARGET = [
    ("seq(x^2+x,x,100,105)", list(range(100,106)), lambda x:x*x+x),
    ("seq((x-2)^2,x,125,101,6)", list(range(125,100,-6)), lambda x:(x-2)**2),
    ("seq(-4*x+2,x,1012,1000,-4)", [1012,1008,1004,1000], lambda x:-4*x+2),
    ("seq(x^3-2*x,x,-800,-796)", list(range(-800,-795)), lambda x:x**3-2*x),
    ("seq(x^2,x,46342,46342)", [46342], lambda x:x*x),
    ("seq((x+2)^6,x,126,128)", [126,127,128], lambda x:(x+2)**6),
]
# Controls for the preexisting fast path plus unsupported coeffs, exponent,
# nonexact args, decimal mode, longer allocation, and symbolic body.
FOLDED = [("sum(seq(x^2,x,1001,1100))", sum(x*x for x in range(1001,1101)))]
CONTROL = [
    ("seq(x^2+x,x,1,30)", False), ("seq(1/3+x,x,100,105)", False),
    ("seq(x^7,x,70,72)", False), ("seq(x^2,x,130,131,1.0)", False),
    ("seq(x^2,x,999,1004)", True), ("seq(x^2,x,131,261)", False),
    ("seq(sin(x),x,128,132)", False), ("seq(x^2,x,65537,65539)", False),
    ("seq(x^3,x,1001,1005,0)", False), ("seq(x^2,x,[110,124])", False),
]
def main():
    p=argparse.ArgumentParser()
    p.add_argument("elf",type=Path)
    p.add_argument("--baseline",type=Path)
    opt=p.parse_args()
    rows=[(expr,False) for expr,_,_ in TARGET]+[(expr,False) for expr,_ in FOLDED]+CONTROL
    new=counts(opt.elf,rows)
    for (expr,ks,f),(result,_,_) in zip(TARGET,new):
        wanted="["+",".join(str(f(k)) for k in ks)+"]"
        assert result[0] == 0 and result[1].replace(" ","")==wanted,(expr,result,wanted)
    for (expr,wanted),(result,_,_) in zip(FOLDED,new[len(TARGET):]):
        assert result[0] == 0 and result[1]==str(wanted),(expr,result,wanted)
    if opt.baseline:
        old=counts(opt.baseline,rows)
        for (expr,_),a,b in zip(rows,old,new):
            assert a[0]==b[0],(expr,a,b)
            print(expr, "cold",a[1][:2],"->",b[1][:2],
                  "warm",a[2][:2],"->",b[2][:2],flush=True)
        n=len(TARGET)+len(FOLDED)
        for group,L,R in [("target",old[:n],new[:n]),("control",old[n:],new[n:])]:
            print(group,"(ARM instructions, model page reads)")
            for i,when in ((1,"cold"),(2,"warm")):
                a,b=[tuple(sum(row[i][j] for row in result) for j in (0,1))
                     for result in (L,R)]
                print(when,a,"->",b,flush=True)
    print("PASS",len(rows),flush=True)
if __name__=="__main__":
    main()
