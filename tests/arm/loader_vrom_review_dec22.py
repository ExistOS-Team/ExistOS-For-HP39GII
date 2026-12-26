"""Sensitivity of ordinary workflows to VROM victim-cache capacity.

This is a translated block/read trace model, not hardware: every configuration
retains the 128 mapped page slots, 16 pinned pages and 2KB sibling reads. An
unbounded victim cache estimates the minimum reads in this particular model.
It does NOT model physical PTE ownership, shrinking when the allocator is busy,
interrupts, writes, MMU, hardware timings or the exact implementation.
"""
from argparse import ArgumentParser
from collections import OrderedDict
from pathlib import Path
from unicorn import UC_HOOK_BLOCK, UC_HOOK_MEM_READ
from keypad import run
from fatfs import FatFs
from surface import Surface
from python_app import PythonKeys


class Pager:
    def __init__(self, capacity):
        self.capacity = capacity
        self.mapped = OrderedDict()
        self.victim = OrderedDict()
        self.faults = self.reads = 0

    def save(self, page):
        self.victim[page] = True
        self.victim.move_to_end(page)
        if len(self.victim) > self.capacity:
            self.victim.popitem(last=False)

    def touch(self, page):
        if page in self.mapped:
            return
        self.faults += 1
        hit = self.victim.pop(page, False)
        if len(self.mapped) == 128:
            while next(iter(self.mapped)) < 16:
                self.mapped.move_to_end(next(iter(self.mapped)))
            self.save(self.mapped.popitem(last=False)[0])
        if not hit:
            self.reads += 1
            if page ^ 1 not in self.mapped:
                self.save(page ^ 1)
        self.mapped[page] = True


class Trace:
    def __init__(self, c):
        self.models = [Pager(n) for n in (10, 74, 106, 4096)]
        self.last = None
        c.u.hook_add(UC_HOOK_BLOCK, self.span, begin=0x100000, end=0x4fffff)
        c.u.hook_add(UC_HOOK_MEM_READ, self.read, begin=0x100000, end=0x4fffff)
        c.u.ctl_flush_tb()

    def update(self, page):
        if page == self.last:
            return
        self.last = page
        for m in self.models:
            m.touch(page)

    def span(self, u, addr, size, _):
        self.update((addr-0x100000)>>10)
        if (addr & 1023) + size > 1024:
            self.update(((addr-0x100000)>>10)+1)

    def read(self, u, kind, addr, size, value, user):
        self.span(u,addr,size,user)

    def report(self, name):
        print(name, 'reads', [m.reads for m in self.models],
              'faults', [m.faults for m in self.models], flush=True)


def main(path):
    print('Victim capacity = 10, 74, 106, effectively unbounded', flush=True)
    for name, keys in (
        ('Calc fractions', '1 SLASH 3 ENTER . . F3 F3 TIMES 3 ENTER . .'),
        ('Calc history', '1 PLUS 1 ENTER . . 2 PLUS 3 ENTER . . UP UP DOWN F2 3 ENTER . .'),
        ('Plot', 'SYMB ENTER ENTER DOWN X X2 ENTER . . PLOT . . RIGHT RIGHT LEFT LEFT NUM DOWN UP'),
    ):
        meter = None
        def observe(c,k,fb):
            nonlocal meter
            if k is None:
                meter = Trace(c)
        run(path,FatFs(),keys+' HOME',settings=True,observe=observe)
        meter.report(name)
    s = Surface(path, direct=True)
    meter = Trace(s.c)
    s.settle()
    for key in ('RIGHT','LEFT','UP','DOWN'):
        s.tick(key)
    s.finish()
    meter.report('3D')
    d=PythonKeys(path,{'/a.py':b'1\n'*500+b'print(1)\n'})
    meter=Trace(d.c)
    for k in 'DOWN ENTER F1 SH DOWN UP DOWN'.split():
        d.tick(k)
    d.finish()
    meter.report('Python')


if __name__=='__main__':
    p=ArgumentParser(description=__doc__)
    p.add_argument('sys',type=Path)
    main(p.parse_args().sys)
