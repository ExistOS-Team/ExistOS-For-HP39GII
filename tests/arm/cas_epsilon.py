"""DEC rank-gate regression on ARM. Compare the config UI and Digits(n).

Pass an ELF and, optionally, --baseline previous.elf. Uses the linked
CalcEngine, Giac context, matrix editor, FIFO and mock FatFs. No device.
"""
import argparse
import json
import struct

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0
from cas_selective import (MATRIX, TEXT, DECIMAL, EXACT, PIVOT, GENERIC,
                           Calc, begin, take, observe, answer, SAVE, READ)
from fatfs import PRIMARY, FatFs, snapshot
from fd import H, CFG, DEC
from keypad import run

EPS = '_ZN4giac7epsilonEPKNS_7contextE'
SMALL = 'rref([[sqrt(2),1],[0,1]])'
EYE = '[[1,0.0],[0.0,1]]'
PACKED = 9.999999999999965e-13


def cfg(path, old=False):
    c = Calc(path)
    ev = observe(c)
    addresses = []
    pc = c.sym[EPS] & ~1
    c.u.hook_add(UC_HOOK_CODE, lambda u, *_: addresses.append(u.reg_read(UC_ARM_REG_R0)),
                 begin=pc, end=pc)
    c.u.ctl_flush_tb()
    assert answer(c, SMALL, True) == EYE and ev == [PIVOT]*2
    assert len(set(addresses)) == 1 and addresses[0]
    p = c.call(c.sym[EPS], addresses[0])

    def epsilon():
        return struct.unpack('<d', c.u.mem_read(p, 8))[0]

    assert epsilon() == 1e-12
    for n in range(1, 14):
        assert answer(c, 'Digits(%d)' % n) == str(n)
        assert epsilon() == PACKED
        ev.clear()
        assert answer(c, SMALL, True) == EYE
        assert ev == ([GENERIC] if old else [PIVOT]*2), (n, ev)
        assert epsilon() == PACKED
    assert answer(c, 'scientific_format(1)') == '1'
    ev.clear()
    assert answer(c, SMALL, True) == EYE
    assert ev == ([GENERIC] if old else [PIVOT]*2)
    assert answer(c, 'scientific_format(0)') == '0'
    for val in ('1e-6','1e-14','1.00000000001e-12','9.9999999999e-13','1e-12'):
        answer(c, 'epsilon('+val+')')
        prior = epsilon()
        assert (prior == PACKED) == (val == '1e-12')
        for reset in (False, True):
            if reset:
                assert answer(c, 'Digits(6)') == '6'
            ev.clear()
            assert answer(c, SMALL, True) == EYE
            assert ev == ([PIVOT]*2 if not old and val == '1e-12' else [GENERIC])
            assert epsilon() == prior
    # Hit the *adjacent stored doubles* too, not just parsed literals,
    # which are themselves quantized by the CAS. No widened tolerance.
    count = 0
    for v in (1e-12, PACKED):
        base, = struct.unpack('<Q', struct.pack('<d', v))
        for delta in range(-16, 17):
            buf = struct.pack('<Q', base + delta)
            c.u.mem_write(p, buf)
            current = epsilon()
            ev.clear()
            assert answer(c, SMALL, True) == EYE
            fast = current == 1e-12 or (not old and current == PACKED)
            assert ev == ([PIVOT]*2 if fast else [GENERIC]), (current, ev)
            assert bytes(c.u.mem_read(p, 8)) == buf
            count += 1
    print('PASS 13 Digits, SCI, custom and reset epsilon,', count, 'adjacent stored values')


def math(path, old=False):
    c = Calc(path)
    ev = observe(c)
    assert answer(c, 'Digits(6)') == '6'
    cases = [
        ('rref('+TEXT+')', 3),
        ('rref([[sqrt(2),1,1],[0,1,4]])', 2),
        ('rref([[sqrt(2),1],[2*sqrt(2),2]])', 0),
        ('rref([[sqrt(2),1],[sqrt(2),1+1/10000000]])', 0),
        ('rref([[sqrt(2),1.5],[1,2]])', 0),
        ('rref([[1,i],[0,1]])', 0),
    ]
    results = []
    for expr, rank in cases:
        ev.clear()
        begin(c, expr, True)
        c.worker()
        row = take(c)
        assert row[0] == 0
        if rank and not old:
            assert ev == [PIVOT]*rank, (expr, ev)
        else:
            assert GENERIC in ev, (expr, ev)
        results.append(row)
    assert results[0] == (0, DECIMAL, '')
    assert results[1][2] == '[[1,0,-3/2*sqrt(2)],[0,1,4]]'
    ev.clear()
    assert answer(c, 'rref('+TEXT+')') == EXACT and PIVOT not in ev
    print('PASS DEC/EXACT, augmented, singular, near-dependent, float and complex')
    return results


def fifo(path, mode, old=False):
    v = FatFs()
    c = Calc(path, volume=v)
    c.grid(SAVE, 'M1', MATRIX)
    assert c.grid(READ, 'M1') == MATRIX
    assert c.shutdown() == ('M1\t'+TEXT+'\n').encode()
    slot = v.files[PRIMARY]
    saved = b'E\trref(M1)\t0\n'
    prefix = 'SH HOME DOWN RIGHT DOWN RIGHT DOWN RIGHT F6 ' if mode == 2 else DEC
    keys = 'UP F1 ENTER . . F3 F3 SH ENTER ENTER . . HOME'
    if mode == 1:
        saved += b'E\tDigits(6)\t6\n'
        prefix += 'UP F1 ENTER . . UP UP '
    v = FatFs({H:snapshot(1, saved), PRIMARY:slot})
    events = []

    def hook(c, key, fb):
        if key is None:
            events.append(observe(c))

    run(path, v, prefix+keys, settings=True, observe=hook)
    result = v.files['/calc_history.bak']
    expected = saved + (b'A\tDigits(6)\t6\n' if mode == 1 else b'')
    expected += ('A\trref(M1)\t'+DECIMAL+'\nA\tans\t'+DECIMAL+'\n').encode()
    assert result == snapshot(2, expected)
    assert v.files[PRIMARY] == slot
    if old and mode == 1:
        assert GENERIC in events[0] and PIVOT not in events[0]
    else:
        assert events[0] == [PIVOT]*3
    opt = json.loads(v.files[CFG])
    assert (opt['calc_digits'], opt['calc_scientific']) == ((6, True) if mode == 2 else (0, False))
    print('PASS real FIFO M1/F3/Ans case', mode)
    return result, opt


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--baseline')
    args = p.parse_args()
    cfg(args.elf)
    matrix = math(args.elf)
    configs = [fifo(args.elf, i) for i in range(3)]
    if args.baseline:
        # The optional comparison can also point at a post-fix predecessor.
        old = Calc(args.baseline)
        observed = observe(old)
        answer(old, 'Digits(6)')
        answer(old, SMALL, True)
        legacy = GENERIC in observed
        cfg(args.baseline, legacy)
        assert math(args.baseline, legacy) == matrix
        assert [fifo(args.baseline, i, legacy) for i in range(3)] == configs
        print('PASS same answers/history/slot/config; prior fallback:', legacy)
