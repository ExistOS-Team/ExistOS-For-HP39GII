"""R1: no removal of an older durable value when a new value is RAM-only."""
import argparse

from calc import Calc, FatFs, GRID_IO, READ, SAVE
from fatfs import ALTERNATE, PRIMARY, snapshot

OLD = b'q\t19\ns\t7\n'
CURRENT = 's:=1.000000000001*x'
COEFF = '(coeff(s,x,1)-1.000000000001)*1e12'


def reopen(elf, calc):
    return Calc(elf, volume=FatFs(calc.volume.files))


def check(elf, old=False):
    c = Calc(elf, volume=FatFs({PRIMARY: snapshot(4, OLD)}))
    c.evaluate(CURRENT)
    assert c.evaluate(COEFF) == '0.0'
    assert c.evaluate('q') == '19'
    c.shutdown()
    r = reopen(elf, c)
    if old:
        assert c.volume.committed == b'q\t19\n'
        assert r.evaluate('s') == 's'
        print('PASS initial candidate loses older ordinary value after RAM-only reassignment')
        return
    assert c.volume.files == {PRIMARY: snapshot(4, OLD)} and not c.volume.writes
    assert r.evaluate('s') == '7'

    # Verify old data is still present after enough successful unrelated
    # commits to rotate both generations, not merely left in a stale backup.
    r.evaluate(CURRENT)
    for i in range(1, 4):
        r.grid(SAVE, 'M1', [[i]])
        assert b's\t7\n' in r.volume.committed
        assert r.evaluate(COEFF) == '0.0'
    newest = reopen(elf, r)
    assert newest.evaluate('s') == '7'
    assert newest.grid(READ, 'M1') == [['3']]

    # Replacing the current RAM value intentionally with a persistable value
    # supersedes the old line. Purging a name that was RAM-only must remove it.
    newest.evaluate('s:=8')
    newest.shutdown()
    n = reopen(elf, newest)
    assert n.evaluate('s') == '8'
    n.evaluate(CURRENT)
    n.evaluate('purge(s)')
    n.grid(SAVE, 'M1', [['5']])
    assert b's\t' not in n.volume.committed and reopen(elf, n).evaluate('s') == 's'

    # A RAM-only value without an older row is not invented or serialized.
    n.evaluate(CURRENT)
    n.grid(SAVE, 'M1', [['6']])
    assert b's\t' not in n.volume.committed

    # The '24 ordinary' bound retains existing names before considering
    # newly introduced names, even when the latter sort first.
    full = b''.join(b'v%02d\t%d\n' % (i, i) for i in range(24))
    d = Calc(elf, volume=FatFs({PRIMARY: snapshot(0xffffffff, full)}))
    d.evaluate('a0:=9999')
    d.grid(SAVE, 'L1', [['1']])
    assert d.volume.files[ALTERNATE] == snapshot(0, b'L1\t[1]\n' + full)
    assert d.evaluate('a0') == '9999'
    f = reopen(elf, d)
    assert f.evaluate('v23') == '23' and f.evaluate('a0') == 'a0'

    # A CRC-bad newer generation allows fallback to the previous verified
    # line. An ambiguous I/O error after startup leaves both files intact.
    good = snapshot(10, OLD)
    broken = snapshot(11, b'q\t19\ns\t30\n')[:-1] + b'X'
    d = Calc(elf, volume=FatFs({PRIMARY: good, ALTERNATE: broken}))
    d.evaluate(CURRENT)
    d.volume.read_error = ALTERNATE
    d.grid(SAVE, 'L1', [['2']], error=GRID_IO)
    assert d.volume.files == {PRIMARY: good, ALTERNATE: broken} and not d.volume.writes
    d.volume.read_error = None
    d.grid(SAVE, 'L1', [['2']])
    assert d.volume.committed == b'L1\t[2]\n' + OLD
    assert reopen(elf, d).evaluate('s') == '7'

    # Ordinary safe values exercise extreme exponents, signed real and
    # nested container restoration alongside the old-line logic.
    x = Calc(elf, volume=FatFs({PRIMARY: snapshot(4, OLD)}))
    x.evaluate(CURRENT)
    x.evaluate('u:=[-1.2345678901234567e-100,1.2345678901234567e100,1.0,7/16]')
    x.evaluate('j:=[[1.0,-0.125],[1/7,0.125]]')
    x.shutdown()
    x = reopen(elf, x)
    assert x.evaluate('s') == '7'
    for expr in ('(u[0]+1.2345678901234567e-100)*1e100',
                 '(u[1]-1.2345678901234567e100)*1e-100',
                 'j[0,1]+0.125', 'j[1,1]-0.125'):
        assert x.evaluate(expr) == '0.0', expr
    assert x.evaluate('type(u[2])') == 'real'
    assert x.evaluate('u[3]') == '7/16'
    assert x.evaluate('j[1,0]') == '1/7'
    print('PASS R1 retention, multiple generations, cap, CRC/I/O, purge and precision edges')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--expect-old', action='store_true')
    args = parser.parse_args()
    check(args.elf, args.expect_old)
