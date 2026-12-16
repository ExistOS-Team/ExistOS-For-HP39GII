"""Exercise real ARM allocation refusals and restart from the desktop menu.

The allocator stub fails only the named request. Everything else, including
result snapshots, the VM and actual heap accounting, runs in the linked ELF.
"""
import argparse

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_LR, UC_ARM_REG_PC

from python_app import PythonKeys


class Refuse(PythonKeys):
    def reject_once(self, low, high, fn):
        rejected = []

        def refuse(u, pc, size, data):
            n = u.reg_read(UC_ARM_REG_R0)
            if not rejected and low <= n <= high:
                rejected.append(n)
                u.reg_write(UC_ARM_REG_R0, 0)
                u.reg_write(UC_ARM_REG_PC, u.reg_read(UC_ARM_REG_LR))

        pos = self.c.sym['malloc'] & ~1
        h = self.u.hook_add(UC_HOOK_CODE, refuse, begin=pos, end=pos)
        self.u.ctl_flush_tb()
        try:
            fn()
        finally:
            self.u.hook_del(h)
            self.u.ctl_flush_tb()
        assert len(rejected) == 1 and not self.worker
        assert not self.disk.dirs and not self.disk.handles and not self.disk.writes
        assert self.u.mem_read(self.c.sym['g_cas_stack_busy'], 1) == b'\0'
        return rejected[0]

    def resume(self, entry):
        if not hasattr(self, 'app_bytes'):
            saved = self.u.context_save()

            def launch():
                super(Refuse, self).resume(entry)
            self.app_bytes = self.reject_once(4608, 5120, launch)
            assert self.exited and not self.started
            assert self.c.call(self.c.sym['getHeapAllocateSize']) == self.before
            # Replay the launcher key with the actual post-failure heap.
            self.u.context_restore(saved)
        super().resume(entry)


def check(path):
    files = {'/a.py': b'print(1)\n#'.ljust(1024, b'a'),
             '/b.py': b'print(2)\n#'.ljust(8192, b'b')}
    w = Refuse(path, files.copy())
    w.tick('DOWN')
    w.reject_once(1025, 1025, lambda: w.tick('ENTER F5'))
    assert not w.started
    w.tick('F6 ENTER')
    size = w.reject_once(1026, 1200, lambda: w.tick('F1'))
    w.tick('F1 SH DOWN SH RIGHT 9')  # full draft refuses extra byte
    w.reject_once(24576, 24576, lambda: w.tick('F5'))
    assert not w.started
    w.tick('F5')
    assert w.execute() == b'1'
    w.tick('F1 F6 F6 DOWN')
    w.reject_once(8193, 8193, lambda: w.tick('ENTER F5'))
    assert w.started == 1
    w.tick('F6 ENTER F1 F5')  # 8 KiB script can run but cannot become a draft
    assert w.execute() == b'2'
    assert w.disk.files == files and w.started == 2
    stack = w.finish()
    print('PASS app', w.app_bytes, 'draft', size, 'max touched UI / VM', *stack,
          'five allocation refusals, heap recovered, two runs')
    return w.app_bytes, size


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('elf')
    p.add_argument('--baseline')
    args = p.parse_args()
    app, draft = check(args.elf)
    if args.baseline:
        old_app, old_draft = check(args.baseline)
        assert app <= old_app + 8 and draft <= old_draft + 8
