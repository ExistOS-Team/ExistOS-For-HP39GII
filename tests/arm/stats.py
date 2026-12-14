"""ARM926: L1..9 → NUM → Fit / Plot, with the real local CAS and display.
Optionally pass --baseline opt7/sys.elf to compare the read-only worker
against a single DEC aggregate expression, not against a prior Stats command.
"""
import argparse
import hashlib
import math
import statistics
import struct
from unicorn import UC_HOOK_BLOCK
from calc import Calc, SAVE, READ, ENGINE, GRID, TEXT
from fatfs import FatFs, PRIMARY, snapshot
from keypad import run
from numeric import answer
from slots import Probe


def query(c, x, y=0, *, cancel=False, err=0, matrix=0):
    payload = GRID.pack(4, matrix, x-1, 0, y, 0, b'', *([b'']*25))
    c.u.mem_write(TEXT, payload)
    sent = c.call(c.sym['_ZN10CalcEngine9beginGridERK8CalcGridb'], ENGINE, TEXT, 0)
    if matrix or y > 9 or x > 9:
        assert not sent
        return
    assert sent
    if cancel:
        c.call(c.sym['_ZN10CalcEngine12abortCurrentEv'], ENGINE)
    c.worker()
    assert c.call(c.sym['_ZN10CalcEngine8takeGridEP8CalcGrid'], ENGINE, TEXT)
    data = c.u.mem_read(TEXT, GRID.size)
    op, kind, idx, rows, cols, status, sizes, *cells = GRID.unpack(data)
    assert (op, kind, idx) == (4, 0, x-1)
    assert status == err, (x, y, rows, cols, status, err)
    if err:
        return (cols, rows)
    vals = struct.unpack_from('<13d2B', data, 15)
    assert (rows, cols) == vals[-2:] and cols == y
    if y:
        # Both input columns are copied in their original row order.
        pairs = struct.unpack_from('<48d', data, 15+160)
        assert min(pairs[:2*rows:2]) == vals[3] and max(pairs[1:2*rows:2]) == vals[9]
    return vals


def close(got, ref):
    assert math.isclose(got, ref, rel_tol=3e-13, abs_tol=1e-323), (got, ref)


def checks(path):
    v = FatFs()
    c = Calc(path, volume=v)
    assert not any(name.startswith('__gmp') for name in c.sym)
    assert {'mp_cnt_lsb', 'mp_count_bits', '_Z9mpz_get_dRK6mp_int'} <= c.sym.keys()
    for disabled in ('cone(1)', 'latex(1/2)', 'pari(3)'):
        assert 'Not available' in c.evaluate(disabled)
    assert c.evaluate('1/3+2/3') == '1'
    assert c.evaluate('2^100-1') == str(2**100-1)
    # Verify an exact integer beyond the packed-decimal precision and
    # ordinary fractions survive the actual slot storage path and reopening.
    xs = [2**50+i for i in range(7)]
    ys = [3*x+2 for x in xs]
    for j, values in enumerate([xs, ys, ['1/3', 'sqrt(2)', 'pi'], [1], [1, 1, 1]], 1):
        c.grid(SAVE, 'L'+str(j), [[v] for v in values])
    stored = v.files.copy()
    c.shutdown()
    v = FatFs(stored)
    c = Calc(path, volume=v)
    assert c.grid(READ, 'L1') == [[str(i)] for i in xs]
    assert c.grid(READ, 'L3') == [['1/3'], ['sqrt(2)'], ['pi']]
    assert c.evaluate('17') == '17'
    q = query(c, 1, 2)
    assert q[:5] == (statistics.mean(xs), 2.0, math.sqrt(28/6), xs[0], xs[-1])
    assert q[10:13] == (3., 2., 1.)
    q = query(c, 3)
    close(q[0], statistics.mean([1/3, math.sqrt(2), math.pi]))
    q = query(c, 4, 4)
    assert math.isnan(q[2]) and q[1] == 0 and all(math.isnan(n) for n in q[10:13])
    q = query(c, 5, 3)
    assert all(math.isnan(n) for n in q[10:13])
    q = query(c, 3, 5)
    assert q[10:12] == (0., 1.) and math.isnan(q[12])
    assert query(c, 3, 4, err=8) == (4, 0)      # length mismatch
    assert query(c, 8, err=1) == (8, 0)        # empty
    assert query(c, 1, 8, err=1) == (8, 0)
    query(c, 10)
    query(c, 1, 10)
    query(c, 1, matrix=1)
    query(c, 1, 2, cancel=True, err=5)
    assert c.evaluate('ans+1') == '18'
    assert query(c, 1, 2)[10:13] == (3., 2., 1.)
    assert c.grid(READ, 'L1') == [[str(i)] for i in xs]
    assert not v.writes and v.files == stored
    c.shutdown()
    assert not v.writes and v.files == stored
    c = Calc(path, volume=FatFs(stored))
    for expr, err, row in [('[4,x,3]', 9, 2), ('[i,3,4]', 9, 1), ('[1,2^60+1,3]', 10, 2),
                         ('[[1],[2]]', 1, 0), ('[]', 1, 0), ('42', 1, 0)]:
        c.evaluate('L9:='+expr)
        assert query(c, 3, 9, err=err) == (9, row)
    c.evaluate('L9:=[2^60,2^61]')
    assert query(c, 9)[3:5] == (2**60, 2**61)
    for scale in [1e-300, 1e300]:
        c.evaluate('L9:=[%s,-%s]'%(scale, scale))
        q = query(c, 9)
        assert q[0] == 0
        close(q[1], scale)
        close(q[2], math.sqrt(2)*scale)
    broken = FatFs({PRIMARY:b'#Calc1 '})
    bad = Calc(path, volume=broken)
    query(bad, 1, err=6)
    assert bad.shutdown() is None and not broken.writes
    print('PASS real CAS ABI, exact slot round-trip, 1/2-var, ranges, invalid rows, abort + Ans')


def ui(path):
    saved = {PRIMARY:snapshot(77, b'L1\t[1,2,3,4,5]\nL2\t[-6,1,2,1,7]\nL3\t[1,2]\n')}
    v = FatFs(saved)
    frames, jobs = [], []
    def observe(c, key, fb):
        if key is None:
            def block(uc, addr, size, data):
                if addr == entry:
                    jobs.append(len(frames))
            entry = c.sym['_ZN10CalcEngine11runStatsJobEv']&~1
            c.u.hook_add(UC_HOOK_BLOCK, block, begin=entry, end=entry)
        else:
            frames.append(bytes(c.u.mem_read(fb, 128*127)))
    run(path, v, 'SH 7 . NUM . 2 . F4 LEFT RIGHT RIGHT F2 F1 F3 3 . F3 F5 . ON '
               'NUM . VIEWS F6 HOME', observe=observe)
    assert len(set(frames[i] for i in [2, 4, 6, 7, 8, 10, 11, 12, 15])) == 9
    assert frames[7] == frames[9]  # wrap, then back to the first point
    assert frames[6] == frames[13] == frames[16] == frames[18]    # old fit survives bad Y
    assert frames[2] == frames[19] == frames[22] and frames[4] == frames[21]
    assert len(jobs) == 5, jobs  # no worker during plot, point trace or page switches
    assert v.files == saved and not v.writes
    # Open both lists using only hardware keys and commit, then view the
    # same values via the VIEWS picker. No hidden draft save by NUM.
    v = FatFs()
    run(path, v, 'VIEWS 6 . ENTER 1 ENTER 2 ENTER 3 F5 . RIGHT ENTER '
               '5 ENTER 7 ENTER 9 F5 . LEFT NUM . 2 . F4 RIGHT F6 ENTER '
               'BS 4 NUM F6 F5 F6 HOME')
    assert v.committed == b'L1\t[1,2,3]\nL2\t[5,7,9]\n' and v.writes == 2
    print('PASS APPS → Lists → NUM → Y selection, Fit, Plot trace, draft and Back',
          hashlib.sha256(b''.join(frames)).hexdigest())


def meter(path, baseline):
    v = Probe()
    c = Calc(path, volume=v)
    c.grid(SAVE, 'L1', [[i] for i in range(24)])
    c.grid(SAVE, 'L2', [[5*i+1] for i in range(24)])
    def block(uc, addr, size, data):
        v.blocks += 1
    c.u.hook_add(UC_HOOK_BLOCK, block)
    c.u.ctl_flush_tb()
    counts = []
    for paired in (False, True):
        v.blocks = 0
        if baseline:
            expr = ('mean(L1),mean(L2),stddev(L1),stddev(L2),stddevp(L1),stddevp(L2),'
                  'min(L1),max(L1),min(L2),max(L2),linear_regression(L1,L2),correlation(L1,L2)'
                  if paired else 'mean(L1),stddev(L1),stddevp(L1),min(L1),max(L1)')
            got = answer(c, '['+expr+']', True)
            assert got.startswith('[11.5,') and got.endswith(',0.0,23,1,116,5,1,1]' if paired else ',0.0,23]'), got
        else:
            q = query(c, 1, 2 if paired else 0)
            assert q[0] == 11.5 and q[3:5] == (0, 23)
            close(q[1], math.sqrt(575/12))
            close(q[2], math.sqrt(50))
            if paired:
                assert q[5] == 58.5 and q[8:13] == (1, 116, 5, 1, 1)
        counts.append(v.blocks)
    print('24 rows: 1-var and paired worker blocks', 'DEC expression' if baseline else 'Stats', counts)
    return counts


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description = __doc__)
    cli.add_argument('--baseline')
    cli.add_argument('elf')
    args = cli.parse_args()
    checks(args.elf)
    ui(args.elf)
    current = meter(args.elf, False)
    if args.baseline:
        previous = meter(args.baseline, True)
        assert all(2*x < y for x, y in zip(current, previous))
