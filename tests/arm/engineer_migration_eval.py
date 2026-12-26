#!/usr/bin/env python3
"""Retired Study templates have no code; compare twelve mathematical tasks on linked ARM CAS."""
from argparse import ArgumentParser
from pathlib import Path
from calc import Calc

CASES={
 'solve(x^2-9,x)':'list[-3,3]',
 'linsolve([x+y=3,x-y=1],[x,y])':'[2,1]',
 'fsolve(x^3-x-1,x,1)':'1.32471795724',
 'det([[1,2],[3,4]])':'-2',
 'rref([[1,2],[3,4]])':'[[1,0],[0,1]]',
 'eigenvals([[2,0],[0,3]])':'3,2',
 'abs(3+4*i)':'5',
 'arg(1+i)':'1/4*pi',
 'conj(3+4*i)':'3-4*i',
 'diff(x^3,x)':'3*x^2',
 'int(x^2,x,0,1)':'1/3',
 'factor(x^2-9)':'(x-3)*(x+3)',
}
if __name__=='__main__':
    p=ArgumentParser();p.add_argument('elf',type=Path);p.add_argument('baseline',type=Path);a=p.parse_args()
    old,new=Calc(a.baseline),Calc(a.elf)
    for expr,want in CASES.items():
        prev,actual=old.evaluate(expr),new.evaluate(expr)
        assert prev==actual==want,(expr,prev,actual,want)
        print('PASS',expr,actual,flush=True)
