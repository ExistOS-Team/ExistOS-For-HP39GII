#!/usr/bin/env python3
"""Natural nesting stress: use keypad's existing 4 KiB stack watermark.
This does not include RTOS caller frames or the 72-byte exception task frame.
"""
import argparse
from pathlib import Path
from natural_equation_review import run

DEEP = {
    'abs': 'abs('*13+'1'+')'*13,
    'radical': 'sqrt('*12+'((123456)/(987654))'+')'*12,
    'lists': '[['*11+'((3)/(4))'+']]'*11,
    'binom': 'comb('*10+'x'+',2)'*10,
    'sum': 'sum('*11+'x^2'+',x,1,3)'*11,
    'root': 'root('*11+'((7)/(2))'+',3)'*11,
    'fraction': '(('+'((' * 11 +'123456'+')/(123456))'*11+')/(2))',
    'mix':'sum(root(abs(sqrt(comb(((1)/(2)),3))),3),x,1,4)',
}

def test(elf):
    for name,draft in DEEP.items():
        print(elf,name,len(draft),flush=True)
        assert len(draft)<=191
        run(elf,'UP F1 SH LEFT RIGHT RIGHT RIGHT RIGHT RIGHT SH RIGHT LEFT LEFT LEFT LEFT LEFT',draft)

if __name__=='__main__':
    a=argparse.ArgumentParser(description=__doc__)
    a.add_argument('elf',type=Path,nargs='+')
    for e in a.parse_args().elf:test(e)
