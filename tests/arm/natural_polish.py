#!/usr/bin/env python3
"""Exercise natural input through real keypad dispatch on a linked calculator."""
import argparse
from fractions import Fraction
from pathlib import Path
from edition import png
from fd import KEYS
from natural_equation_review import run
from numeric import Calc, begin, take

KEYS.update(ABC=26, POW=49, ALPHA=56)

def physical(elf):
    def test(keys, wanted, value=None, seed=None):
        seq=('UP F1 ' if seed else '')+keys+' ENTER . .'
        req,hist,_=run(elf,seq,seed)
        assert req==[wanted] and hist[-1][:2]==('E',wanted),(seq,req,hist)
        if value is not None:
            assert Fraction(hist[-1][2])==value,(seq,hist,value)
    test('1 PLUS 2 SIN 0','1+2*sin(0)',1)
    test('2 SH X2 9','2*sqrt(9)',6)
    test('3 SH 3','3*pi')
    test('2 ALPHA 1','2*x')
    test('2 ALPHA ALPHA 1 PLUS 1','2*X+1')
    test('2 SH ALPHA 1 2 SH ALPHA PLUS 1','2*xy+1')
    test('LP 2 PLUS 3 RP LP 4 PLUS 1 RP','(2+3)*(4+1)',25)
    test('1 PLUS 2 SH F1 F5 X2 BS F6 PLUS 3','1+2+3',6)
    test('SH RIGHT SH F1 LEFT SH LP ON SH RP','theta',seed='sin(0)<=theta')
    test('SH LEFT RIGHT BS','+2',2,seed='theta+2')
    test('SH LEFT RIGHT RIGHT BS','12',12,seed='1!=2')
    test('LEFT RIGHT BS BS 2 ABC 2','((2)/(2))',1,seed='2^3')
    test('LEFT RIGHT BS BS 2 ABC 2','((2)/(2))',1,seed='2**3')
    test('SH LP ON SH RP','-3**(2)',-9,seed='-3**(2)')
    test('SH LP ON SH RP','((1)/(2))^2',Fraction(1,4),seed='((1)/(2))^2')
    test('SH LP ON SH RP','3+-2',1,seed='3+-2')
    c=Calc(elf)
    for expr,value in (
        ('root(64,3)',4),('surd(-27,3)',-3),('abs(((1)/(2)))',Fraction(1,2)),
        ('comb(5,2)',10),('logb(8,2)',3),('int(x,x,-1,1)',0),
        ('sum(x^2,x,1,4)',30),('product(x,x,1,4)',24),('limit(sin(x)/x,x,0)',1)):
        begin(c,expr);c.worker()
        code,text,_=take(c)
        assert code==0 and Fraction(text)==value,(expr,code,text)
    print('PASS 16 keypad routes with untouched submission bytes, plus 9 linked Giac numeric oracles')

def image_cells(elf):
    for raw,keys in [
        (None,'7 2 ABC'),('sqrt(((3)/(4)))','UP F1'),('root(((27)/(64)),3)','UP F1'),
        ('surd(-27,3)','UP F1'),('abs(((1)/(2)))+theta','UP F1'),('((1)/(2))^2','UP F1'),
        ('theta<=alpha+beta','UP F1'),('x**(n)+x^3','UP F1'),
        ('int(((3)/(2))*x,x,-1,1)','UP F1'),('sum(x^2,x,1,10)','UP F1'),
        ('product(x,x,1,4)+comb(5,2)','UP F1'),('logb(8,2)+diff(x^3,x,2)','UP F1'),
        ('limit(sin(x)/x,x,0)','UP F1'),('[1,((2)/(3))]','UP F1'),
        ('sum(,x,,8)','UP F1'),('x^alpha+1','UP F1 SH LEFT RIGHT RIGHT')
    ]:
        _,_,frames=run(elf,keys,raw)
        yield frames[len(keys.split())-1]

def evidence(elf,out,old):
    out.mkdir(parents=True,exist_ok=True)
    cells=list(image_cells(elf))
    png(out/'natural-1x.png',cells,1,4)
    png(out/'natural-2x.png',cells,2,4)
    threshold=bytes(((15 if x>>4>=8 else 0)<<4)|(15 if x&15>=8 else 0) for x in range(256))
    png(out/'natural-1bit.png',[f.translate(threshold) for f in cells],2,4)
    if old:
        before=list(image_cells(old))
        def pair(a,b):
            return [frame for row in zip(a,b) for frame in row]
        png(out/'natural-before-after-1x.png',pair(before,cells),1,4)
        png(out/'natural-before-after-1bit.png',pair(
            [f.translate(threshold) for f in before],[f.translate(threshold) for f in cells]),2,4)

if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('elf',type=Path)
    ap.add_argument('--old-elf',type=Path)
    ap.add_argument('--out',type=Path)
    a=ap.parse_args()
    physical(a.elf)
    if a.out: evidence(a.elf,a.out,a.old_elf)
