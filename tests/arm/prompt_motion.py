"""ARM MicroPython input() shape transitions, queued edits and LCD rectangles.

No keyboard or pixel state is patched. The optional reference is an older
same-toolchain ELF. Only worker scheduling and platform services are stubbed.
"""
import argparse
from collections import deque
import hashlib

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0

from draft_motion import Screen
from python_input import Prompt, KEYS


class DisplayPrompt(Prompt):
    screen = None

    def monitor(self):
        self.screen = Screen(self)
        self.count, self.area = 0, 0
        self.sequence = hashlib.sha256()
        self.queue = deque()

        def fifo(uc, addr, size, opaque):
            if self.queue and uc.reg_read(UC_ARM_REG_R0) == 0xffffffff:
                uc.reg_write(UC_ARM_REG_R0, KEYS[self.queue.popleft()] | 0x10000)

        a = self.c.sym['ll_vm_pop_key'] & ~1
        self.fifo = self.u.hook_add(UC_HOOK_CODE, fifo, begin=a, end=a)
        self.u.ctl_flush_tb()

    def tick(self, keys, exit=False):
        if not self.screen:
            return super().tick(keys, exit)
        first, *rest = keys.split(':')
        self.queue.extend(rest)
        self.screen.lcd.clear()
        frame = super().tick(first, exit)
        assert not self.queue, (keys, self.queue)
        assert frame == self.screen.lcd.pixels, ('stale LCD', self.count, keys)
        if keys != '.':
            self.count += 1
            self.area += self.screen.lcd.area()
            self.sequence.update(frame)
        return frame

    def end(self):
        self.screen.close()
        self.screen = None
        self.u.hook_del(self.fifo)
        self.finish()


def replay(elf):
    lines = [
        '1 2 3 4 5 6 7 8 9 0 BS 0 UP LEFT 2 DOWN BS LEFT LEFT 3 RIGHT ENTER',
        'ALPHA X F1 X F2 X F1 SH BS F2 PLUS SH RIGHT LEFT BS F4 RIGHT 3 ENTER',
        '1 '*39+'LEFT RIGHT UP RIGHT RIGHT BS BS 2 UP DOWN SH BS 0 ENTER',
        '3 '*64+'4 LEFT LEFT 5 UP DOWN BS BS 7 8 9 UP BS RIGHT DOWN LEFT ENTER',
        '1:2:3:4 LEFT:BS:7:RIGHT LEFT:2:BS UP:1:2:3:4 DOWN:SH:BS 5:6:7:8 ENTER',
        'SH BS SH 3 ALPHA F2 2 F1 4 F1 RIGHT DOWN F4 LEFT BS RIGHT F5',
    ]
    src = ('for i in range(%d):\n    x=input("v? ")\n    print(i, len(x))\n' % len(lines)).encode()
    w = DisplayPrompt(elf, src)
    w.tick('DOWN F5')
    w.monitor()
    out = w.interact(lines)
    assert b'2 1\n' in out and b'3 64\n' in out and b'4 4\n' in out, out
    w.end()
    print('PASS', w.count, 'prompt frames, including multi-key FIFO; LCD', w.area,
          'pixels; digest', w.sequence.hexdigest()[:16], 'stack', w.ui_used, w.worker_used)
    return out, w.sequence.digest(), w.area


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf')
    p.add_argument('--baseline')
    args = p.parse_args()
    now = replay(args.elf)
    if args.baseline:
        old = replay(args.baseline)
        assert old[:2] == now[:2]
        assert now[2] < old[2]
