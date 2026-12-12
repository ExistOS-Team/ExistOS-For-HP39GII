"""Replay selected Calc jobs through a model of the 1 KiB VROM pager.

Use python3 tests/arm/vrom.py path/to/sys.elf [other.elf]. Start with
empty caches after CAS init and retain them across jobs. Count translated
block spans and data reads from vmROM. This is a locality estimate, not
wall time: there are no interrupts, UI redraws, peripheral or TLB costs.
"""
from collections import OrderedDict
import sys

from unicorn import UC_HOOK_BLOCK, UC_HOOK_MEM_READ

sys.dont_write_bytecode = True
from calc import Calc

JOBS = [
    'x+x', 'factor(x^4-1)', 'diff(sin(x)^2,x)',
    'rref([[1,2,3],[3,4,5]])',
    'rref([[sqrt(2),sqrt(3),sqrt(6)],[1,2,3]])',
    'int(sqrt(1-x^2),x,0,1)', 'solve(x^2-5*x+6,x)',
    'expand((x+y)^6)',
    'rref([[sqrt(2),sqrt(3),sqrt(5),sqrt(7)],[1,2,3,4]])',
    '100!',
    '2+3*4', 'ans/5', 'sqrt(2)+sqrt(8)', 'factor(x^6-1)',
    'diff(x^4+2*x^2+3,x)', 'diff(exp(x)*cos(x),x)', 'int(1/(1+x^2),x)',
    'solve(x^2-4,x)', 'limit(sin(x)/x,x,0)', 'expand((x-y)^4)',
    'sum(k^2,k,1,20)', 'det([[1,2,3],[3,5,1],[1,2,1]])',
    'inv([[1,2],[3,5]])', 'gcd(123456,654321)', 'factor(1234567)',
    'sin(pi/6)', 'sqrt(2)+sqrt(8)', 'exp(2.1)', '1/3',
    'x+x', 'x+x', 'x+x', '100!', '100!', '100!',
]


class Pager:
    def __init__(self):
        self.pages = OrderedDict()
        self.victims = OrderedDict()
        self.faults = self.reads = 0

    def save(self, page):
        self.victims[page] = True
        self.victims.move_to_end(page)
        if len(self.victims) > 10:
            self.victims.popitem(last=False)

    def touch(self, page):
        if page in self.pages:
            return  # mapped pages do not trap
        self.faults += 1
        hit = self.victims.pop(page, False)
        if len(self.pages) == 128:
            while next(iter(self.pages)) < 16:
                self.pages.move_to_end(next(iter(self.pages)))
            self.save(self.pages.popitem(last=False)[0])
        if not hit:
            self.reads += 1
            if page ^ 1 not in self.pages:
                self.save(page ^ 1)
        self.pages[page] = True

    def span(self, uc, addr, size, user):
        p = (addr - 0x100000) >> 10
        self.touch(p)
        if (addr & 1023) + size > 1024:
            self.touch(p+1)

    def read(self, uc, kind, addr, size, value, user):
        self.span(uc, addr, size, user)


for path in sys.argv[1:]:
    print(path)
    calc = Calc(path)
    pager = Pager()
    calc.u.hook_add(UC_HOOK_BLOCK, pager.span, begin=0x100000, end=0x4fffff)
    calc.u.hook_add(UC_HOOK_MEM_READ, pager.read, begin=0x100000, end=0x4fffff)
    for index, expr in enumerate(JOBS, 1):
        faults, reads = pager.faults, pager.reads
        calc.evaluate(expr)
        print('faults', pager.faults-faults, 'sector reads', pager.reads-reads)
        if index == 10:
            print('first 10 faults', pager.faults, 'sector reads', pager.reads)
    print('total faults', pager.faults, 'sector reads', pager.reads)
