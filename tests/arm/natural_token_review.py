"""Review R1: actual keypad, exact rational oracle, unchanged clipboard."""
import argparse
import math
from fractions import Fraction as F
from pathlib import Path
from natural_equation_review import run
from natural_keys import KEYS
from numeric import Calc,begin,take

def check(elf):
    def submit(keys,want,value,raw=None):
        keys=('UP F1 ' if raw is not None else '')+keys+' ENTER . .'
        req,h,_=run(elf,keys,raw)
        assert req==[want] and h[-1][:2]==('E',want),(keys,req,h)
        assert F(h[-1][2])==value,(keys,h,value)
    held=[
        ('1.25','LEFT LEFT LEFT X2',F(5,4)),
        ('1.25','LEFT LEFT LEFT ABC',F(5,4)),
        ('1.25','LEFT LEFT LEFT SH F1 LEFT X2 F6',F(5,4)),
        ('1e-3','LEFT LEFT X2',F(1,1000)), ('1e-3','LEFT X2',F(1,1000)),
        ('.5E+2','LEFT X2',50),
        ('2(3+4)','SH LEFT RIGHT X2',14), ('2(3+4)','X2',14),
        ('2^2 (3+4)','SH LEFT RIGHT RIGHT RIGHT X2',2**14),
        ('1+'*95+'2','ABC',97)]
    for raw,keys,v in held:
        submit(keys,raw,v,raw)
    for raw,keys,want,v in [
        ('1.25','LEFT LEFT LEFT X2 9','19.25',F(77,4)),
        ('2**3','X2','(2**3)^2',(2**3)**2),
        ('2**3','SH LEFT RIGHT X2','(2^2)**3',(2**2)**3),
        ('2**-3','X2','(2**-3)^2',F(2)**-6),
        ('2(3+4)','SH F1 F5 X2','(2(3+4))^2',(2*(3+4))**2),
        ('3**(-2)','ABC 2 BS BS 1','((3**(-2))/(1))',F(1,9))]:
        submit(keys,want,v,raw)
    for keys,want,v in [
        ('NEG 2 X2','-2^2',-(2**2)),('LP NEG 2 RP X2','(-2)^2',(-2)**2),
        ('3 SH TIMES ABC 2','((3!)/(2))',F(math.factorial(3),2)),
        ('8 SLASH 4 SLASH 2','8/4/2',F(8,4)/2),
        ('3 ABC SH X2 1 6','((3)/(sqrt(16)))',F(3,math.isqrt(16))),
        ('3 ABC SH X2 BS 1','((3)/(1))',3),
        ('ABC 2 DOWN ENTER 3','((2)/(3))',F(2,3))]:
        submit(keys,want,v)
    for raw,v in [('2**3',8),('2^2(3+4)',16384),('2^(3)(4)',4096),
                  ('1e-3',F(1,1000)),('3^2!',9),('2^(3)!',64)]:
        submit('SH LP ON SH RP',raw,v,raw)
    for text in ('int(x,x,,4)','sin()'):
        req,h,_=run(elf,'UP F1 ENTER . .',text,result='13')
        assert not req and h==[('E',text,'13')],(req,h)
    c=Calc(elf)
    for text,v in [('2^2(3+4)',2**(2*7)),('2^2 (3+4)',2**(2*7)),
                   ('(2^2)*(3+4)',2**2*7),('2^(2)*(3+4)',2**2*7),
                   ('2^(3)(4)',2**(3*4)),('(2**3)^2',(2**3)**2),
                   ('2**3^2',2**(3**2)),('2**(3)/(4)',F(2**3,4))]:
        begin(c,text);c.worker();code,data,_=take(c)
        assert code==0 and F(data)==v,(text,code,data,v)
    req,h,_=run(elf,'UP F1 LEFT LEFT X2 ENTER . .','1..2e-3')
    assert req==['1..2e-3'] and h[-1]==('E','1..2e-3','1 .. .2e-2'),(req,h)
    print('PASS 30 physical routes, 2 missing-field stops and 8 independent worker oracles')

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('elf',type=Path);check(p.parse_args().elf)
