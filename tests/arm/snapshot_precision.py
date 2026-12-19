"""Round-trip machine precision through the linked Calc worker and RAM FatFs.

Pass --expect-old with either sealed R2 ELF to verify the observed failure.
The subtraction oracle compares against the original input after restart,
not against a second persistence path with the same formatter.
"""
import argparse
import struct

from calc import Calc, FatFs, GRID_SLOT_LIMIT, GRID_TOO_LONG, READ, SAVE, ENGINE, TEXT

D = '0.12345678901234567'
I = '0.7654321987654321'


def check(elf, old=False):
    c = Calc(elf, volume=FatFs({}))
    for expr in [
        f'a:=[1.000000000001,{D},1.0,4/9]',
        f'b:=[[1.000000000001,-{D}],[2.0,1/3]]',
        f'n:=[1,[{D},-2.5e-12]]',
        f'L1:=[1.0,{D}+{I}*i]',
        f'z:=-{D}-{I}*i',
        'L2:=[1,0.125+0.25*i]',
        't:=set[1.000000000001,2.0]',
        's:=1.000000000001*x',
        'q:=set[7,8]',
        'w:=[0.1000000000001,0.1000000000001,0.1000000000001,'
        '0.1000000000001,0.1000000000001,0.1000000000001,0.1000000000001]',
    ]:
        c.evaluate(expr)
    invariants = [
        ('(a[0]-1.000000000001)*1e12', '0.0'),
        (f'(a[1]-{D})*1e12', '0.0'),
        (f'(b[0,1]+{D})*1e12', '0.0'),
        (f'(n[1][0]-{D})*1e12', '0.0'),
        ('(n[1][1]+2.5e-12)*1e15', '0.0'),
        (f'(re(L1[1])-{D})*1e12', '0.0'),
        (f'(im(L1[1])-{I})*1e12', '0.0'),
        (f'(re(z)+{D})*1e12', '0.0'),
        (f'(im(z)+{I})*1e12', '0.0'),
        ('type(a[2])', 'real'),
        ('a[3]', '4/9'),
        ('b[1,1]', '1/3'),
        ('q', 'set[7,8]'),
    ]
    for expr, result in invariants:
        assert c.evaluate(expr) == result, expr
    payload = c.shutdown()
    r = Calc(elf, volume=FatFs(c.volume.files))
    if old:
        assert b'a\t[1.,.123456789,1,4/9]\n' in payload
        assert b't\tset[1.,2]\n' in payload and b'w\t' in payload
        for expr, result in invariants[:4] + invariants[5:9]:
            assert r.evaluate(expr) != result, expr
        print('PASS expected R2 loss of precision reproduced')
        return
    for expr, result in invariants:
        assert r.evaluate(expr) == result, expr
    assert r.evaluate('(min(t)-1.000000000001)*1e12') == '0.0'
    assert b't\tset[1.000000000001,2.0]\n' in payload
    assert all(name + b'\t' not in payload for name in (b's', b'w'))

    # The actual VARS reply keeps its display formatting, while the bit
    # consumed by the existing *RAM only marker uses the real snapshot.
    c = Calc(elf, volume=FatFs({}))
    c.evaluate('s:=1.000000000001*x')
    c.evaluate('w:=[' + ','.join(['0.1000000000001'] * 7) + ']')
    c.evaluate(f'a:=[1.0,{D}]')
    assert c.call(c.sym['_ZN10CalcEngine13beginListVarsEv'], ENGINE)
    c.worker()
    assert c.call(c.sym['_ZN10CalcEngine12takeVarsListEP11CalcVarList'], ENGINE, TEXT)
    count, = struct.unpack('<I', c.u.mem_read(TEXT, 4))
    catalog = {}
    for index in range(count):
        item = c.u.mem_read(TEXT + 4 + 73 * index, 73)
        catalog[bytes(item[:24]).split(b'\0')[0]] = (bytes(item[24:72]).split(b'\0')[0], item[72] & 2)
    assert catalog[b's'] == (b'1.*x', 2)
    assert catalog[b'w'][1] and not catalog[b'a'][1]

    # A high-precision complex cell cannot fit in the 25-character editor.
    # Don't load a rounded substitute that could be saved by a nearby edit.
    r.grid(READ, 'L1', error=GRID_TOO_LONG)
    assert r.evaluate(f'(re(L1[1])-{D})*1e12') == '0.0'
    small = r.grid(READ, 'L2')
    assert small[0] == ['1']
    small[0] = ['9']
    r.grid(SAVE, 'L2', small)
    assert r.evaluate('L2[0]') == '9'
    assert r.evaluate('re(L2[1])-0.125') == '0.0'
    assert r.evaluate('im(L2[1])-0.25') == '0.0'
    assert len(payload) > 0 and all(len(line.split(b'\t')[1]) <= 96 for line in payload.splitlines())
    # A special approximate binding in a mandatory slot cannot erase
    # the previous durable snapshot while committing another grid.
    r.evaluate('L9:=[1.000000000001*x]')
    original = r.volume.files.copy()
    r.grid(SAVE, 'M9', [['123']], error=GRID_SLOT_LIMIT)
    assert r.volume.files == original
    assert r.grid(READ, 'M9') == [['', ''], ['', '']]
    print('PASS precision, exact leaves, bounded session-only and grid rollback')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--expect-old', action='store_true')
    args = parser.parse_args()
    check(args.elf, args.expect_old)
