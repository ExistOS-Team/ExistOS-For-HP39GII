"""HOME -> 2 / MicroPython input() on the actual ARM code.
Stub only board services, files, scheduling and a counted notify mailbox.
Compare optional baseline output, including ring wrap and partial lines.
"""
import argparse
import hashlib
import struct
from pathlib import Path

from unicorn import UC_HOOK_BLOCK, UC_HOOK_CODE
from unicorn.arm_const import (UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0,
                               UC_ARM_REG_SP)
from python_app import KEYS, PythonKeys, RETURN
from python_flow import Meter, repaint
KEYS.update(ALPHA=56, VARS=24, COMMA=48)


class Prompt(PythonKeys):
    def __init__(self, path, source, **kwargs):
        super().__init__(path, {'/a.py': source}, **kwargs)
        self.posts = 0
        self.events = []
        self.records = []
        self.partial = []
        self.park = self.c.sym['ulTaskGenericNotifyTake'] & ~1

        def notify(u, pc, size, opaque):
            assert [u.reg_read(UC_ARM_REG_R0+i) for i in range(4)] == [7, 0, 0, 2]
            self.posts += 1
            u.reg_write(UC_ARM_REG_R0, 1)

        def departed(u, pc, size, kind):
            assert self.worker is None and self.started == self.ended
            assert u.mem_read(self.c.sym['g_cas_stack_busy'], 1) == b'\0'
            self.events.append(kind)

        for name, hook in [('xTaskGenericNotify', notify), ('launchCalc', departed),
                           ('performShutdown', departed)]:
            a = self.c.sym[name]
            self.u.mem_write(a & ~1, bytes.fromhex('7047' if a & 1 else '1eff2fe1'))
            self.u.hook_add(UC_HOOK_CODE, hook, name, begin=a & ~1, end=a & ~1)
        self.u.ctl_flush_tb()

    def tail(self):
        first, count, col = struct.unpack('<iii', self.u.mem_read(self.job + 64*41, 12))
        assert 0 <= first < 64 and 1 <= count <= 64 and 0 <= col <= 40
        return b'\n'.join(bytes(self.u.mem_read(self.job + ((first+i)%64)*41, 41)).split(b'\0')[0]
                          for i in range(count))

    def interact(self, lines, measure=False, *, confirm_exit=None):
        assert self.worker and not self.disk.handles
        c, u = self.c, self.u
        ui = u.context_save()
        u.reg_write(UC_ARM_REG_SP, self.stack+28672)
        u.reg_write(UC_ARM_REG_LR, RETURN)
        u.reg_write(UC_ARM_REG_R0, self.job)
        entry = self.worker
        finish = c.sym['vTaskSuspend'] & ~1
        closing = False
        requested = self.posts
        for i in range(len(lines)+1):
            stop = u.hook_add(UC_HOOK_CODE, lambda u, *args: u.emu_stop(),
                              begin=self.park, end=self.park)
            u.ctl_flush_tb()
            u.emu_start(entry, finish, timeout=10_000_000)
            u.hook_del(stop)
            pc = u.reg_read(UC_ARM_REG_PC)
            if i == len(lines):
                assert pc == finish, (i, hex(pc), hex(self.park))
                break
            assert pc == self.park, (i, hex(pc), self.tail())
            assert [u.reg_read(UC_ARM_REG_R0+j) for j in range(3)] == [0, 1, 0xffffffff]
            entry = u.reg_read(UC_ARM_REG_LR)
            u.reg_write(UC_ARM_REG_R0, 1)
            worker = u.context_save()
            u.context_restore(ui)
            # A queued Enter must not answer a prompt that has never been
            # drawn. Human time (including the 32-bit clock rollover) does
            # not count as 30s of program execution.
            before = self.tick('ENTER')
            self.ms = (self.ms+37000) & 0xffffffff
            assert self.tick('.') == before and self.posts == requested+i
            self.records.append(before)
            keys = lines[i].split()
            closing = keys[-1] in ('HOME', 'APPS', 'AUTO') or keys[-2:] == ['SH','ON']
            for j, key in enumerate(keys):
                if key == 'AUTO':
                    for name in ('ll_rtc_get_sec', 'SystemCheckAutoPowerOff'):
                        a = c.sym[name]
                        val = 2 if name == 'll_rtc_get_sec' else 1
                        u.mem_write(a & ~1, bytes([val])+bytes.fromhex('207047' if a & 1 else '00a0e31eff2fe1'))
                    u.ctl_flush_tb()
                    self.tick('.')
                elif j < len(keys)-1:
                    if measure:
                        m = Meter(self)
                        frame = self.tick(key)
                        cost = m.get()
                        self.u.mem_write(c.sym['UIForceRefresh'], b'\1')
                        m = Meter(self)
                        assert self.tick('.') == frame
                        self.partial.append((cost, m.get()))
                    else:
                        frame = repaint(self, key)
                    self.records.append(frame)
                    assert self.posts == requested+i
                else:
                    self.tick(key)
            if closing and confirm_exit:
                assert self.posts == requested+i, 'exit key stopped job before confirmation'
                assert not self.events and not self.exited
                self.tick(confirm_exit)
                closing = confirm_exit == 'F5'
            assert self.posts == requested+i+1
            ui = u.context_save()
            u.context_restore(worker)
        value = self.tail()
        self.worker_done += 1
        used = len(u.mem_read(self.stack, 28672).lstrip(b'\xa5'))
        self.worker_used = max(self.worker_used, used)
        assert 0 < used < 28000
        u.context_restore(ui)
        self.tick('.', exit=closing)
        assert self.worker is None and self.ended == self.started
        assert u.mem_read(c.sym['g_cas_stack_busy'], 1) == b'\0'
        return value


def prompts(path):
    stacks = []
    frames = []
    # Real example, clock wrap and typo correction. No cursor position or
    # application state is patched to get into the prompt.
    w = Prompt(path, Path(__file__).resolve().parents[2].joinpath('examples/python/scale.py').read_bytes())
    w.ms = 0xfffffff0
    w.tick('DOWN ENTER F5')
    result = w.interact(['1 4 LEFT BS 3 ENTER', 'NEG 1 DOT 2 5 F3 1 F5'], True)
    assert result == b'Rows? 34\nScale? -1.25e1\nTotal: -425.0', result
    for fast, full in w.partial:
        assert 0 < fast[2] <= 256*34 and full[2] == 256*127, (fast, full)
    assert sum(t[0][2] for t in w.partial) < len(w.partial)*1024
    work = [sum(t[i][0] for t in w.partial) for i in (0, 1)]
    area = [sum(t[i][2] for t in w.partial) for i in (0, 1)]
    assert work[0]*2 < work[1]
    w.tick('F5')
    assert b'Total: 8.0' in w.interact(['2 ENTER', '4 F5'])
    w.tick('F5')
    assert b'EOFError' in w.interact(['4 2 F4 SH BS F4'])
    w.tick('F5')
    assert b'Execution stopped.' in w.interact(['1 ENTER', 'HOME'])
    stacks.append(w.finish())
    frames += w.records

    w = Prompt(path, b'x=input()\nprint("len", len(x))\n')
    w.tick('DOWN F5')
    assert w.interact(['ENTER']) == b'\nlen 0'
    w.tick('F5')
    assert w.interact(['ALPHA VARS SIN F1 X F2 1 ALPHA 1 ENTER']) == b'AEd x1\nlen 6'
    w.tick('F5')
    long_line = w.interact(['7 '*64 + '9 UP RIGHT 2 DOWN BS 5 ENTER'])
    assert long_line == b'7'*40 + b'\n' + b'7'*23 + b'5\nlen 64', long_line
    w.tick('F5')
    w.ms += 30_100
    # Already past the deadline on entering input: never park or re-arm.
    assert b'Execution stopped.' in w.interact([])
    frames += w.records
    stacks.append(w.finish())

    w = Prompt(path, b'try:\n print(input("n? "))\nexcept:\n print("swallowed")\n')
    w.tick('DOWN F5')
    for key in ('1 2 ON', 'F6'):
        assert w.interact([key]) == b'n? \nExecution stopped.'
        w.tick('F5')
    assert w.interact(['5 ENTER']) == b'n? 5\n5'
    # Sentinels for leading/trailing spaces and safe empty EOF.
    w.tick('F5')
    assert w.interact(['F2 2 F2 ENTER']) == b'n?  2 \n 2 '
    w.tick('F5')
    assert w.interact(['F4']) == b'n? \nswallowed'
    frames += w.records
    stacks.append(w.finish())

    # Stop before launching another application or powering off. Stub the
    # destinations themselves; the Python app must release all resources.
    for key, name in [('APPS', 'launchCalc'), ('SH ON', 'performShutdown'),
                      ('AUTO', 'performShutdown')]:
        w = Prompt(path, b'input("Test? ")\n')
        w.tick('DOWN F5')
        assert b'Execution stopped.' in w.interact([key]) and w.events == [name]
        stacks.append(w.finish())
    print('input frames', len(frames), hashlib.sha256(b''.join(frames)).hexdigest()[:16],
          'edit/full ARM blocks', work, 'edit/full pixels', area,
          'UI/worker', *map(max, zip(*stacks)))


def output(path):
    cases = [
        b"line='0123456789abcd'*24\nfor i in range(80):print(line)\n",
        b"for i in range(80):print('0123456789abcd'*12)\n",
        b"for i in range(180):print('i:',i,i*i)\n",
        b"for i in range(95):print('foo\\tbar\\r\\naaa\\x00\\x08\\x7f\\xff'*4)\n",
        b"for i in range(64):print('Q'*40)\n",
        b"for i in range(88):print('X'*(i%47),end='\\r\\n' if i%3 else '\\n\\n')\n",
    ]
    costs, evidence = [], []
    for source in cases:
        w = PythonKeys(path, {'/print.py': source})
        w.tick('DOWN F5')
        blocks = 0

        def count(u, pc, size, data):
            nonlocal blocks
            blocks += 1

        handle = w.u.hook_add(UC_HOOK_BLOCK, count)
        w.u.ctl_flush_tb()
        result = w.execute()  # Enter worker through completion + UI result
        w.u.hook_del(handle)
        assert b'Error' not in result
        if source.startswith(b'for i in range(64)'):
            assert result == b'\n'.join([b'Q'*40]*64)
        costs.append(blocks)
        evidence.append((result, w.frames[-1]))
        w.finish()
    return costs, evidence


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--baseline')
    args = parser.parse_args()
    prompts(args.elf)
    costs, values = output(args.elf)
    if args.baseline:
        base, previous = output(args.baseline)
        assert values == previous
        print('output old', base)
    print('output new', costs)
    print('PASS input(), edit/submit/cancel, exits, clock wrap, timeout and output ring')
