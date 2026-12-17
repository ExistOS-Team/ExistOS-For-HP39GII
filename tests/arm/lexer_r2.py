"""Check every linked ASCII range and Calc symbol behavior against the prior release."""
import sys
from pathlib import Path

from calc import TEXT
from math_release import inventory
from numeric import Calc, answer, begin, take


def verify(old, new):
    base, c = Calc(old), Calc(new)
    linked, _, _, _ = inventory(new, c)
    symbol = c.sym['_ZN4giacL14hpBuiltinIndexEPKc']
    supported = {}
    for ix, name in enumerate(linked):
        if name.isascii() and not name.startswith('r'):
            # Existing alias/order for unindexed names is deliberately untouched.
            supported.setdefault(name, ix)
    keys = set(supported) | {n + '0' for n in supported} | {n[:-1] for n in supported}
    keys |= {chr(n) for n in range(1, 128)}
    for name in sorted(keys):
        if name.startswith('r'):
            continue
        c.u.mem_write(TEXT, name.encode() + b'\0')
        got = c.call(symbol, TEXT)
        assert got == (supported.get(name, -1) & 0xffffffff), (name, got)
    expressions = ('sin(0)+cos(0)', 'DIGITS', 'aNewName:=7', 'aNewName+2',
                   'left:=3', 'right:=5', 'left+right', 'Ans+1', 'reverse([2,3])',
                   'diff(sin(x),x)', 'factor(x^2-1)', 'pi', 'evalf(pi)',
                   'log(2.0)', 'ANDY:=11', 'ANDY', '0.7e−8', 'ΣLIST([2,3])',
                   '(2..7)', 'sum(k,k,1,9)', '1+')
    for expr in expressions:
        answers=[]
        for calc in (base, c):
            begin(calc, expr, False, False)
            calc.worker()
            answers.append(take(calc))
        assert answers[0]==answers[1], (expr, answers)
    print('PASS',len(supported),'distinct registered ASCII names,',len(keys),'ordinal probes and',len(expressions),'Calc expressions')


if __name__ == '__main__':
    verify(Path(sys.argv[1]), Path(sys.argv[2]))
