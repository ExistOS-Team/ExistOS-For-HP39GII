"""Linked ARM digit conversion, snapshots and real APPS/ENTER results.
Translated blocks are a workload proxy, not calculator timings.
"""
import argparse
import hashlib
import math
import random
import struct
from fractions import Fraction

from unicorn import UC_HOOK_BLOCK, UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R2, UC_ARM_REG_LR, UC_ARM_REG_PC

from calc import Calc, TEXT, RESULT, READ, SAVE, INDEX, GRID_RESTORE_FAILED
from editor import replay
from fatfs import FatFs, snapshot, PRIMARY, ALTERNATE
from keypad import KEYS
from numeric import answer


def raw(path):
    c = Calc(path)
    rng = random.Random(39)
    values = [0, 1, -1]
    for n in (2**k for k in (1, 6, 27, 28, 29, 31, 32, 63, 64, 84, 112, 113, 252, 1024, 1999)):
        values.extend((n-1, n, n+1, -n-1))
    for k in (5, 8, 10, 16, 40, 101, 125, 300):
        values.extend((10**k - 1, 10**k, -10**k - 1))
    values += [rng.getrandbits(rng.randrange(1, 1801)) * (-1 if i & 1 else 1)
               for i in range(128)]

    def image(n):
        k = (abs(n).bit_length()+27)//28
        limbs = [(abs(n) >> (28*i)) & 0xfffffff for i in range(k)]
        return struct.pack('<iiiI', k, 96, int(n < 0), TEXT+16) + struct.pack('<96I', *(limbs+[0]*(96-k)))

    u = c.u
    for n in values:
        record = image(n)
        # Stop at the first invalid byte, as before. Protect the unused tail.
        u.mem_write(TEXT, image(0)+b'guard')
        u.mem_write(RESULT, (('-' if n < 0 else '')+'000'+str(abs(n))+'z\0').encode())
        assert not c.call(c.sym['mp_read_radix'], TEXT, RESULT, 10)
        assert u.mem_read(TEXT, len(record)+5) == record+b'guard', n
        for base, spec in ((2, 'b'), (8, 'o'), (10, 'd'), (16, 'X')):
            expected = format(n, spec).encode()+b'\0'
            if base != 10 or n.bit_length() < 112:
                assert not c.call(c.sym['mp_radix_size'], TEXT, base, RESULT-8)
                assert c.read32(RESULT-8) == len(expected), (n, base)
            u.mem_write(RESULT-1, b'!'*(len(expected)+2))
            assert not c.call(c.sym['mp_toradix'], TEXT, RESULT, base)
            assert u.mem_read(RESULT-1, len(expected)+2) == b'!'+expected+b'!', (n, base)
            assert u.mem_read(TEXT, len(record)+5) == record+b'guard', (n, base)
    c.shutdown()
    return len(values)


def no_scratch(path):
    c = Calc(path)
    events = []

    def arm(u, pc, size, data):
        if u.reg_read(UC_ARM_REG_R2) == 10 and c.read32(u.reg_read(UC_ARM_REG_R0)) == 8:
            events.append('armed')

    def deny(u, pc, size, data):
        if events == ['armed']:
            assert u.reg_read(UC_ARM_REG_R0) == 8*4
            events.append('denied')
            u.reg_write(UC_ARM_REG_R0, 0)
            u.reg_write(UC_ARM_REG_PC, u.reg_read(UC_ARM_REG_LR))

    for name, hook in (('mp_toradix', arm), ('malloc', deny)):
        pc = c.sym[name] & ~1
        c.u.hook_add(UC_HOOK_CODE, hook, begin=pc, end=pc)
    c.u.ctl_flush_tb()
    n = -(2**211+63)
    text = answer(c, '-2^211-63')
    assert events == ['armed', 'denied'] and text == '-0x%X' % -n, (events, text)
    assert answer(c, text) == str(n)
    c.shutdown()


def modes(path):
    c = Calc(path)
    assert answer(c, 'q:=42') == '42'
    assert 'Ambiguous integer' in answer(c, 'q:=0200000000000000000000047', status=1)
    assert answer(c, 'q') == '42'
    assert answer(c, '021') == '17'
    for fmt, prefix, spec in ((16, '0x', 'X'), (2, '0b', 'b'), (8, '0o', 'o')):
        assert answer(c, prefix+format(2**32-1, spec)) == '-1'
        answer(c, 'integer_format(%d)' % fmt)
        for value in (2**31, 2**31+29, -2**31-7, 2**32-1, 2**32, 2**70+39, -2**83-15):
            text = (str(value) if value.bit_length() == 32 else
                    ('-' if value < 0 else '')+prefix+format(abs(value), spec))
            assert answer(c, str(value)) == text, (fmt, value, text)
            assert answer(c, text) == text, (fmt, value, text)
        answer(c, 'integer_format(10)')
        assert answer(c, '10^400') == '10^400'
        assert answer(c, '10^(-400)') == '10^(-400)'
    c.shutdown()


def snapshots(path):
    bad = b'L2\t[0o21,02000000000000000003]\nq\t0200000000000000000000047\n'
    good = b'q\t17\n'
    for files in ({PRIMARY: bad}, {PRIMARY: snapshot(1, bad)},
                  {PRIMARY: snapshot(1, good), ALTERNATE: snapshot(2, bad)},
                  {PRIMARY: snapshot(7, bad), ALTERNATE: snapshot(6, good)}):
        v = FatFs(dict(files))
        c = Calc(path, volume=v)
        c.grid(INDEX, 'M1', error=GRID_RESTORE_FAILED)
        c.grid(SAVE, 'M1', [[3]], error=GRID_RESTORE_FAILED)
        assert answer(c, 'q') == 'q'
        answer(c, 'q:=111')
        c.shutdown()
        assert v.writes == 0 and v.files == files
    for tag, value in ((b'0o200000000000000000000047', 2**70+39),
                       (b'200000000000000000000047', 200000000000000000000047)):
        v = FatFs({PRIMARY: snapshot(1, b'q\t'+tag+b'\n')})
        c = Calc(path, volume=v)
        assert answer(c, 'q') == str(value)
        c.shutdown()
    canonical = []
    for fmt in (0, 2, 8, 10, 16):
        v = FatFs()
        c = Calc(path, volume=v)
        answer(c, 'integer_format(%d)' % fmt)
        answer(c, 'q:=2^350+1', status=5 if fmt == 2 else 0)
        answer(c, 'L2:=[-17,2^70+39,2^87+3]')
        assert c.grid(READ, 'L2') == [['-17'], [str(2**70+39)], ['0x%X' % (2**87+3)]]
        assert int(answer(c, '70'), 0) == 70
        c.shutdown()
        canonical.append(v.files[PRIMARY])
        assert b'q\t0x' in canonical[-1] and b'L2\t[-17,1180591620717411303463,' in canonical[-1]
        r = Calc(path, volume=FatFs(v.files))
        assert answer(r, 'q-2^350') == '1'
        assert answer(r, 'L2') == '[-17,%d,%d]' % (2**70+39, 2**87+3)
        r.shutdown()
    assert len(set(canonical)) == 1


def workload(path):
    c = Calc(path)
    blocks = divisions = 0
    div = c.sym['__aeabi_uldivmod'] & ~1

    def count(u, pc, size, data):
        nonlocal blocks, divisions
        blocks += 1
        divisions += int(pc == div)

    c.u.hook_add(UC_HOOK_BLOCK, count)
    c.u.ctl_flush_tb()
    costs = []
    for expr, value in [('1/7', '1/7'), ('2^60', 2**60), ('2^500', 2**500),
                        ('2^800', 2**800), ('125!', math.factorial(125)),
                        ('10^400', '10^400'), ('10^(-400)', '10^(-400)'),
                        ('1234567890'*12, '1234567890'*12), ('1234567890'*17, '1234567890'*17),
                        ('(2^700+1)/(2^64+1)', Fraction(2**700+1, 2**64+1))]:
        blocks = divisions = 0
        assert answer(c, expr) == str(value), expr
        costs.append((blocks, divisions))
    c.shutdown()
    KEYS.update(POW=49)
    frames = []
    pressed = []
    for expr, value in [('2^800', str(2**800)), ('10^400', '10^400')]:
        keys = ' '.join(expr).replace('^', 'POW')
        ticks, data = replay(path, keys+' ENTER . . UP F4 RIGHT SH RIGHT ON', True)
        assert data == snapshot(1, ('E\t'+expr+'\t'+value+'\n').encode())
        frames.extend(t.frame for t in ticks)
        i = next(i for i, t in enumerate(ticks) if t.key == 'ENTER')
        pressed.append(sum(t.work for t in ticks[i:i+3]))
    return costs, frames, pressed


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--baseline')
    args = parser.parse_args()
    n = raw(args.elf)
    no_scratch(args.elf)
    modes(args.elf)
    snapshots(args.elf)
    cur, frames, key = workload(args.elf)
    if args.baseline:
        old, seen, pre = workload(args.baseline)
        assert frames == seen
        assert sum(key) * 2 < sum(pre)
        print('radix old (blocks, uldiv) / ENTER:', old, pre)
    print('radix new (blocks, uldiv) / ENTER:', cur, key)
    print('PASS radix', n, 'inputs x 4 bases, scratch failure, snapshots,', len(frames),
          'frames', hashlib.sha256(b''.join(frames)).hexdigest()[:16])
