#!/usr/bin/env python3
"""Save-time A/B: all 18 slots, ordinary fallback, exact no-write and fault handling."""
import argparse
from pathlib import Path
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_LR as LR, UC_ARM_REG_R0 as R0, UC_ARM_REG_R1 as R1, UC_ARM_REG_R2 as R2
from cas_vars import ev, table
from fatfs import FatFs, PRIMARY, ALTERNATE, snapshot
from calc import Calc, GRID_IO, SAVE


def meter(c):
    """Peak bytes of save-phase tracked newlib allocations (requested, not arenas)."""
    live, pending, seen = {}, None, set()
    peak = [0]

    def leave(u, pc, size, _):
        nonlocal pending
        if pending is None or pending[0] != pc:
            return
        _, prior, n = pending
        ptr = u.reg_read(R0)
        if ptr:
            if prior:
                live.pop(prior, None)
            live[ptr] = n
            peak[0] = max(peak[0], sum(live.values()))
        pending = None

    def enter(u, pc, size, kind):
        nonlocal pending
        r1, r2 = u.reg_read(R1), u.reg_read(R2)
        if pending is not None:
            return  # nested allocation/free inside realloc is one logical request
        if kind == '_free_r':
            live.pop(r1, None)
            return
        end = u.reg_read(LR) & ~1
        if end not in seen:
            u.hook_add(UC_HOOK_CODE, leave, begin=end, end=end)
            seen.add(end)
        pending = (end, r1 if kind == '_realloc_r' else 0,
                   r2 if kind == '_realloc_r' else r1 * r2 if kind == '_calloc_r' else r1)

    for name in ('_malloc_r', '_calloc_r', '_realloc_r', '_free_r'):
        pc = c.sym[name] & ~1
        c.u.hook_add(UC_HOOK_CODE, enter, name, begin=pc, end=pc)
    c.u.ctl_flush_tb()
    return peak


def initial():
    # Wide exact integer cells avoid floating-point churn. Matrices exceed a
    # 256-byte chunk, forcing every possible line/chunk alignment in the stream.
    vec = '[' + ','.join(str(7_000_000_000 + j) for j in range(4)) + ']'
    rows = {f'M{i}': '[' + ','.join([vec] * 5) + ']' for i in range(1, 10)}
    rows.update({f'L{i}': vec for i in range(1, 10)})
    rows['q'] = '19'
    return rows


def generate(rows):
    rows = sorted(rows.items())
    newline = '\n'
    return snapshot(4, ''.join(f'{k}\t{v}{newline}' for k, v in rows).encode())


def measure(path):
    v = FatFs({PRIMARY: generate(initial())})
    c = Calc(path, volume=v)
    # Establish the actual serialized spelling of all 18 slots.
    assert ev(c, 'a:=1')[1] == '1'
    c.shutdown()
    latest = v.files[ALTERNATE]
    choices = (False, True)
    measurements = []
    for write in choices:
        w = FatFs({PRIMARY: latest})
        c = Calc(path, volume=w)
        assert ev(c, 'q:=2^376')[0] == 0
        if write:
            assert ev(c, 'a:=2')[1] == '2'
        w.read_bytes = w.reads = w.writes = 0
        peak = meter(c)
        c.shutdown()
        assert not w.handles and w.writes == int(write)
        final = w.files[ALTERNATE] if write else w.files[PRIMARY]
        rows = table(final[25:])
        assert len(rows) == 20 and rows[b'q'] == b'19'
        assert rows[b'a'] == (b'2' if write else b'1')
        assert list(rows) == sorted(rows)
        assert all(rows[k] == val for k, val in table(latest[25:]).items() if k != b'a')
        measurements.append((w.read_bytes, w.reads, w.writes, peak[0]))
    return latest, measurements


def faults(path, latest):
    cases = []
    for mode in ('bad_crc', 'read_error', 'short_write', 'deleted', 'legacy_crlf', 'uppercase'):
        files = {PRIMARY: latest}
        if mode == 'bad_crc':
            # Latest candidate is readable but fails CRC; its provisional q
            # must not leak into the fallback snapshot or catalyze a new write.
            wrong = latest[25:].replace(b'q\t19\n', b'q\t26\n')
            broken = bytearray(snapshot(7, wrong))
            broken[-2] ^= 1
            files[ALTERNATE] = bytes(broken)
        elif mode == 'uppercase':
            files[PRIMARY] = snapshot(4, b'Akeep\t42\n' + latest[25:])
        elif mode == 'legacy_crlf':
            files[PRIMARY] = latest[25:].replace(b'\n', b'\r\n')
        v = FatFs(files)
        c = Calc(path, volume=v)
        assert ev(c, 'q')[1] == '19'
        if mode == 'deleted':
            assert ev(c, 'purge(q)')[0] == 0
            assert ev(c, 'u:=2^376')[0] == 0
            assert ev(c, 'a:=3')[1] == '3'
        else:
            assert ev(c, 'q:=2^376')[0] == 0
        if mode == 'read_error':
            v.read_error = PRIMARY
            c.grid(SAVE, 'M1', [['1']], error=GRID_IO)
            v.read_error = None
        elif mode == 'uppercase':
            assert ev(c, 'Akeep')[1] == '42'
            c.grid(SAVE, 'M1', [['1']])
        elif mode == 'short_write':
            v.short_write = 28
            c.grid(SAVE, 'M1', [['1']], error=GRID_IO)
            v.short_write = None
        c.shutdown()
        assert not v.handles
        if mode == 'bad_crc':
            assert v.files == files and v.writes == 0
        elif mode == 'read_error':
            assert v.files == files and v.writes == 0
        elif mode == 'short_write':
            assert v.files[PRIMARY] == files[PRIMARY]
        else:
            final = table(v.files[ALTERNATE][25:])
            if mode == 'deleted':
                assert b'q' not in final and b'u' not in final and final[b'a'] == b'3'
            elif mode == 'uppercase':
                expected = table(latest[25:])
                expected.update({b'Akeep': b'42', b'M1': b'[[1]]'})
                assert final == expected and list(final) == sorted(final) and v.writes == 1
            else:
                assert final == table(latest[25:])
        cases.append(mode)
    print('PASS', ', '.join(cases))


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf', type=Path)
    p.add_argument('--baseline', type=Path)
    args = p.parse_args()
    latest, now = measure(args.elf)
    print('new (read bytes, calls, writes, tracked requests peak):', now)
    if args.baseline:
        old_latest, old = measure(args.baseline)
        assert old_latest == latest and all(x[0] < y[0] for x, y in zip(now, old))
        print('old (read bytes, calls, writes, tracked requests peak):', old)
    faults(args.elf, latest)
