"""Calc APPS -> ENTER -> HOME, linked firmware over a RAM-backed FatFs.

Use --baseline with the prior same-compiler opt22 ELF. The counters isolate
the shutdown commit; the allocator break is not live heap usage. No real
shutdown, flash timing, concurrent scheduler or power loss is modeled.
"""
import argparse
from collections import Counter

from unicorn import UC_HOOK_CODE, UC_HOOK_BLOCK, UC_HOOK_MEM_WRITE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_LR, UC_ARM_REG_PC

from fatfs import FatFs, snapshot
from keypad import run

HP, HA = '/calc_history.txt', '/calc_history.bak'
ROW = b'E\t' + b'7'*191 + b'\t' + b'8'*255 + b'\n'
FULL = ROW*20
CHANGED = ROW*19 + b'E\t7\t7\n'
OLD = {HP: snapshot(0xffffffff, FULL), HA: snapshot(0xfffffffe, b'E\t3\t3\n')}


class Disk(FatFs):
    def __init__(self, initial):
        super().__init__(initial)
        self.deleted = self.finished = False
        self.ops = Counter()
        self.total = self.in_save = self.borrow = 0
        self.sizes = []
        self.owner = []
        self.done_pc = None

    def held(self):
        return bool(self.calc.u.mem_read(self.calc.sym['g_cas_stack_busy'], 1)[0])

    def call(self, u, addr, size, opaque):
        if self.deleted:
            self.ops[self.functions[addr]] += 1
            self.owner.append(self.held())
            if self.fail_verify:
                self.read_error = HP
        super().call(u, addr, size, opaque)


def commit(path, initial=OLD, *, oom=False, busy=False, cap=None, insns=False, verify_fail=False,
           keys='7 ENTER . . HOME'):
    v = Disk(initial)
    v.short_write = cap
    v.fail_verify = verify_fail

    def hook(c, key, fb):
        if key is not None:
            return
        heap = c.sym['heap']
        base = c.sym['__HEAP_START']
        v.high = max(0, c.read32(heap)-base)

        def growth(uc, access, addr, size, value, data):
            assert addr == heap and size == 4
            v.high = max(v.high, value-base)
        c.u.hook_add(UC_HOOK_MEM_WRITE, growth, begin=heap, end=heap+3)

        def event(uc, pc, size, name):
            if name == 'vTaskDelete':
                assert v.held() and not v.deleted
                v.deleted = True
            elif name == 'SystemTryBorrowCasBuffer' and not v.finished:
                assert v.deleted and not v.held()
                v.borrow = uc.reg_read(UC_ARM_REG_R0)
                if busy:
                    # Model a different owner having just acquired the lease.
                    uc.mem_write(c.sym['g_cas_stack_busy'], b'\x01')
            elif name == 'malloc' and v.deleted:
                n = uc.reg_read(UC_ARM_REG_R0)
                v.sizes.append(n)
                if oom and n >= 8000:
                    uc.reg_write(UC_ARM_REG_R0, 0)
                    uc.reg_write(UC_ARM_REG_PC, uc.reg_read(UC_ARM_REG_LR))
        for fn in ('vTaskDelete', 'malloc', 'SystemTryBorrowCasBuffer'):
            if fn in c.sym:
                p = c.sym[fn] & ~1
                c.u.hook_add(UC_HOOK_CODE, event, fn, begin=p, end=p)
        routine = next(a for k, a in c.sym.items() if k.startswith('_Z15calcStorageSave')) & ~1

        def work(uc, pc, size, opaque):
            if not v.deleted or v.finished:
                return
            if pc == routine:
                v.done_pc = uc.reg_read(UC_ARM_REG_LR) & ~1
            if v.done_pc == pc:
                v.done_pc = None
            if v.done_pc is not None:
                v.in_save += 1
            v.total += 1
        c.u.hook_add(UC_HOOK_CODE if insns else UC_HOOK_BLOCK, work)

    run(path, v, keys, observe=hook)
    v.finished = True
    assert v.deleted and not v.handles and not v.done_pc and v.held() == busy
    return v


def verify(path, old):
    expected = {HP: OLD[HP], HA: snapshot(0, CHANGED)}
    now = commit(path, oom=True)
    assert now.files == expected and now.ops['f_read'] == 11 and now.ops['f_write'] == 2
    assert all(now.owner) and not now.sizes and now.borrow == 8557
    c = now.calc
    # The same gate is used by the native calculator and Python. Exercise
    # both orders without launching a second task on the emulated stack.
    borrow = c.sym['SystemTryBorrowCasBuffer']
    acquire = c.sym['SystemAcquireCasStack']
    release = c.sym['SystemReleaseCasStack']
    assert not c.call(borrow, 0) and not c.call(borrow, 28673) and not now.held()
    assert c.call(borrow, 9001) == c.stack + 28672 - 9001
    assert now.held() and not c.call(acquire, 0, 0, 0) and not c.call(borrow, 1)
    c.call(release)
    assert c.call(acquire, 0, 0, 0) and not c.call(borrow, 9001)
    c.call(release)
    assert not now.held()
    v = commit(path, busy=True)
    assert v.files == expected and v.sizes == [8557]
    v = commit(path, busy=True, oom=True)
    assert v.files == OLD and not v.writes
    v = commit(path, verify_fail=True)
    assert v.files == OLD and not v.writes
    # A repeated evaluation is a no-op on disk when the bounded archive
    # already contains 64 identical cards, just like the legacy 20-card cap.
    for name,n in [('/history5.txt',64)]:
        same = {name: snapshot(12, b'E\t7\t7\n'*n)}
        v = commit(path, same)
        assert v.files == same and not v.writes and v.borrow
    for cut in (0, 24, 25, 1049, 25+len(CHANGED)-1):
        torn = commit(path, cap=cut)
        assert torn.files[HP] == OLD[HP] and len(torn.files[HA]) == cut
        assert commit(path, torn.files).files == expected
    # A verified CRC alone must not authorize discarding a malformed row
    # or a field truncation. Keep both generations byte-for-byte.
    bad = {HP: snapshot(3, b'E\t1+2\t3\nbroken line\nE\t4+5\t9\n'),
           HA: snapshot(2, b'E\t99\t99\n')}
    for row in (b'broken line', b'A\t\t4', b'E\t3\t', b'Q\t2\textra',
                b'E\t1\t1\t2\t3', b'E\tQ\t'+b'x'*256, b'E\tQ\t1\t'+b'0'*64):
        bad[HP] = snapshot(3, b'E\t1+2\t3\n'+row+b'\nE\t4+5\t9\n')
        v = commit(path, bad)
        assert not v.writes and v.files == bad
    legacy = b'E\t3\nA\t1\nA\t1/3\t0.333333\t1/3\r\n1+1\t2'
    v = commit(path, {HP: legacy})
    assert v.files[HP] == legacy and v.files[HA] == snapshot(
        1, b'E\tE\t3\nE\tA\t1\nA\t1/3\t0.333333\t1/3\nE\t1+1\t2\nE\t7\t7\n')
    # A malformed, CRC-invalid provisional row must not poison fallback.
    corrupt = bytearray(snapshot(1, b'broken\n'))
    corrupt[-2] ^= 1
    recovered = commit(path, {HP: OLD[HP], HA: bytes(corrupt)})
    assert recovered.files == expected
    if old:
        prev = commit(old)
        assert prev.sizes == [8557] and prev.files == expected and prev.ops['f_read'] == 73
        assert commit(old, oom=True).files == OLD
        assert commit(old, bad).files != bad
        print('max malloc after task deletion / allocator high water / f_read:',
              (max(prev.sizes), prev.high, prev.ops['f_read']), '->', (0, now.high, now.ops['f_read']))
        for label, a, b in [('blocks', prev, now),
                            ('instructions', commit(old, insns=True), commit(path, insns=True))]:
            print(label, 'commit / all after task deletion:', (a.in_save, a.total), '->', (b.in_save, b.total))
            assert 0 < b.in_save < a.in_save and b.total < a.total and a.files == b.files == expected
    print('PASS history: wrap, lease exclusion, allocation failure, torn snapshots, bad rows and legacy')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--baseline')
    args = parser.parse_args()
    verify(args.elf, args.baseline)
