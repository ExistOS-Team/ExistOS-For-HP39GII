"""Ordinary Giac comma fields: real keypad/UI plus direct linked native worker."""
import argparse
from pathlib import Path
from calc import Calc, RESULT
from fd import FatFs, H, KEYS, session, snapshot
from argument_edit import submit
from keypad import run

KEYS.update(COMMA=48, ALPHA=56, LN=35, LOG=36, ABC=26)
MISSING = (
    'int(x,x,,4)', 'integrate(x,x,,4)', 'limit(x,x,,0)',
    'seq(x,x,,4)', 'product(x,x,,4)', 'series(exp(x),x,,5)', 'gcd(6,,4)',
    'userfun(1,,2)', '[1,,2]', '[[1,,2],[3,4]]', '1,,2', '(1,,2)',
    'gcd(6, ,4)', 'gcd(6,/* comment */,4)', 'gcd(,4)', 'gcd(6,)',
)
GOOD = {
    'sum([1,2,3])': '6', 'sum([])': '0', 'sum(x,x=2..4)': '9',
    'sum(x,x,4,2)': '-3', 'int(x,x,4,2)': '-6',
    'int(x,x,0,4)': '8', 'gcd(6,4)': '2',
    'seq(x,x=1..3)': '1,2,3', 'seq(x,x,4,2)': '[4,3,2]',
    'f()': 'f', '[]': '[]', '[ ]': '[]', 'pystr:="a,,b"': '"a,,b"',
    '[1,]': '[1]', '[1,2][1,]': '2', '[1,2][..1]': '[1,2]',
    '[1,2][0..]': '[1,2]', '[1..,]': '[1 .. 2147483647]',
    '[[1,2],[3,4],]': '[[1,2],[3,4]]', '1+/*  ,,,  */2': '3',
    'linsolve([],[x,y])': '[x,y]',
}


def worker(elf, baseline=None):
    def run_cases(path, expected):
        c=Calc(path)
        # The earlier lexer silently dispatched the call to the defined
        # two-argument overload. Keep the same user definition for both.
        c.evaluate('userfun(a,b):=a+b')
        for expr, result in expected.items():
            got=c.evaluate(expr)
            assert got==result, (expr,got,result)
        return c
    c=run_cases(elf,GOOD)
    for expr in MISSING:
        assert c.evaluate('42')=='42'
        got=c.evaluate(expr)
        assert c.u.mem_read(RESULT,1)[0]==1 and 'syntax error' in got, (expr,got)
        assert c.evaluate('ans')=='42',expr
    assert c.evaluate('userfun(1,2)')=='3'
    if baseline:
        run_cases(baseline,{'int(x,x,,4)':'1/2*x^2+4','limit(x,x,,0)':'0',
                            'gcd(6,,4)':'2','userfun(1,,2)':'3','[1,,2]':'[1,2]'})
    print('PASS native shared parser, 16 negative cases without Ans change and 21 compatibility checks')


def keypad(elf):
    # True keypad routes: one with a physical function blank, another
    # with a nested matrix/list placeholder and one recalled from history.
    g='F2 5 SH DOWN 4'
    v=FatFs()
    assert session(elf,g+' ENTER . .',v)[0]==[] and H not in v.files
    submit(elf,g+' ENTER 6','lcm(6,4)','12')
    submit(elf,'SH 5 1 COMMA COMMA 2 ENTER 3','[1,3,2]','[1,3,2]')
    seed=b'E\tint(x,x,,4)\t0\n'
    v=FatFs({H:snapshot(1,seed)})
    assert session(elf,'UP F1 ENTER 2 ENTER . .',v)[0]==[(b'int(x,x,2,4)',0)]
    assert v.files['/calc_history.bak']==snapshot(2,seed+b'E\tint(x,x,2,4)\t6\n')
    # Both SYMB save keys must retain the draft when the lower bound is blank.
    plot='SYMB DOWN ENTER SH PLUS X SH DOWN SH DOWN SH DOWN 4'
    for confirm in ('ENTER','F5'):
        submit(elf,plot+' '+confirm+' 2 ENTER . . ENTER SH LP F6 APPS SH RP',
               'sum(x,x,2,4)','9')
    f=FatFs({H:snapshot(1,b'E\t[,]\t[]\n')})
    assert session(elf,'UP F1 ENTER . .',f)[0]==[] and f.files[H]==snapshot(1,b'E\t[,]\t[]\n')
    print('PASS actual Calc + SYMB keys, first/middle field repair, and history draft retention')


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--baseline',type=Path)
    args=p.parse_args()
    worker(args.elf,args.baseline)
    keypad(args.elf)
