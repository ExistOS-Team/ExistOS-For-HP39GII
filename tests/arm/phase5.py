"""Linked Calc: finite symmetric integrals, branches, poles and assignment."""
from pathlib import Path
import sys
from cas_root_scope import Calc, ev


def check(path):
    c = Calc(path)
    exact = {
        'sin(x)/(1+x^4),x,-1,1': '0',
        'sin(x)/(1+x^2),x,-1,1': '0',
        'sin(x)^2/x,x,-1,1': '0',
        'sqrt(x^2),x,-1,1': '1',
        '1/x^2,x,-1,1': 'oo',
        'x^(1/2),x,0,1': '2/3',
        'sin(x)/(3+x^6),x,2,-2': '0',
        'sin(x)/(x^6+2),x,-1,1': '0',
    }
    refused = (
        '1/x,x,-1,1', '1/x^2,x,-1,2', '1/x^3,x,-1,1',
        'cos(x)/x,x,-1,1', 'sin(x)/(x^2-1/4),x,-1,1',
        'x^(-3),x,-1,1', 'sin(x)/(x^2-1),x,-1,1',
    )
    for arg, answer in exact.items():
        got = ev(c, 'int('+arg+')')
        assert got[:2] == (0, answer), (arg, got)
    assert ev(c, 'q:=19')[1] == '19'
    for arg in refused:
        old = ev(c, '43/47')
        got = ev(c, 'q:=int('+arg+')')
        assert got == (4, 'undef', ''), (arg, got)
        assert ev(c, 'ans') == old and ev(c, 'q')[1] == '19'
    assert ev(c, 'int(sin(x)/(1+x^4),x,-1,1)', False, True)[:2] == (0, '0')
    assert ev(c, 'int(sin(x)/(x^2-1/4),x,-1,1)', False, True)[:2] == (4, 'undef')
    print('PASS', len(exact), 'values including oo,', len(refused), 'refusals with q and Ans, 2 DEG')


if __name__ == '__main__':
    check(Path(sys.argv[1]))
