"""Independent small, ordinary arithmetic/calculus/linear algebra references.
No large-integer, number-theory, cryptographic or performance work. Each listed
expected value is derived separately from the firmware evaluated expression.
"""
from pathlib import Path
from fractions import Fraction as F
from collections import Counter
import argparse
from numeric import Calc,begin,take
def vectors():
    for k in range(1,15):
        yield 'rational',f'({k}/3-2/5)/(1+{k}/7)',str((F(k,3)-F(2,5))/(1+F(k,7)))
        yield 'derivative',f'subst(diff(x^3+{k}*x^2-x,x),x,2)',str(11+4*k)
        yield 'integral',f'int(3*x^2+2*x+{k},x,0,2)',str(12+2*k)
        yield 'matrix-det',f'det([[{k},2],[3,{k+1}]])',str(k*(k+1)-6)
        yield 'mean',f'mean([{k},2,{2*k+1},9])',str(F(3*k+12,4))
        yield 'finite-sum',f'sum(x^2+{k}*x,x,1,{k})',str(sum(x*x+k*x for x in range(1,k+1)))
        yield 'rational-linear',f'subst(({k+1}*x-3)/7,x,{k}/2)',str((F((k+1)*k,2)-3)/7)
    for expr,expected in [('sin(pi/6)','1/2'),('cos(pi/3)','1/2'),('tan(pi/4)','1'),('exp(0)','1'),('ln(1)','0'),('sqrt(9/16)','3/4'),('abs(-15/4)','15/4'),('min([3,-8,6])','-8')]:
        yield 'elementary',expr,expected
def run(path):
    c=Calc(path); checked=Counter()
    for kind,expr,expected in vectors():
        begin(c,expr,False,False); c.worker(); ans=take(c)
        assert ans[:2]==(0,expected) or list(ans[:2])==[0,expected],(kind,expr,ans,expected)
        checked[kind]+=1
    print('PASS',sum(checked.values()),dict(checked),flush=True)
if __name__=='__main__':
    a=argparse.ArgumentParser();a.add_argument('elf',type=Path);run(a.parse_args().elf)
