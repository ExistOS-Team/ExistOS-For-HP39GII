"""Replay selected Calc jobs through a model of the 1 KiB VROM pager.

Use python3 tests/arm/vrom.py [--supplement|--algebra|--practice] [--check] path/to/sys.elf [other.elf].
Use --check only for comparisons with the same compiler/version. Start with
empty caches after CAS init and retain them across jobs. Count translated
block spans and data reads from vmROM. This is a locality estimate, not
wall time: there are no interrupts, UI redraws, peripheral or TLB costs.
"""
import argparse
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


# Distinct from the original 35-job sequence: no repeated warm-up jobs.
SUPPLEMENT = [
    '(1/3+1/6)^2', 'factor(x^3-8)', 'diff(ln(1+x^2),x)', 'sum(1/k^2,k,1,8)',
    'rref([[1/2,2,3],[1,1/3,4]])', 'int(x*exp(x),x)', 'solve(2*x^2+7*x+3,x)',
    'det([[1,4],[3,5]])', 'expand((x+2*y)^3)', 'sqrt(12)+sqrt(3)', 'cos(pi/3)',
    'gcd(987654,123456)', 'limit((1-cos(x))/x^2,x,0)', 'binomial(12,4)',
    'inv([[1,2],[1,3]])', 'diff(x^2*sin(x),x)', 'simplify((x^2-1)/(x-1))', 'ln(2.5)',
]


# A heavier mix used to identify allocator and Giac scalar hot spots.
ALGEBRA = [
    '(2+3)^4', 'sin(pi/4)^2+cos(pi/4)^2', 'factor(x^4+2*x^2+1)',
    'solve(x^3-x,x)', 'diff(x*ln(x),x)', 'int(1/sqrt(1-x^2),x)',
    'rref([[1,2,4],[2,-1,0]])', 'expand((2*x-3*y)^5)', 'det([[1,2,3],[4,5,6],[1,0,1]])',
    'limit((exp(x)-1)/x,x,0)', 'sum(k^3,k,1,15)', 'sqrt(50)-sqrt(8)',
    'gcd(816,526)', '70!', 'exp(-2.0)',
    'inv([[3,4],[1,2]])', 'simplify((x^3-1)/(x-1))', 'ln(3.1)',
    'diff(sqrt(x^3+1),x)', '1/11+1/13',
]

# Separate, shorter classroom-style inputs, not used to pick symbols.
PRACTICE = [
    '15/44+9/13', 'sqrt(18)+sqrt(32)', '(2^32-1)/3',
    '(x+1)^2-(x-1)^2', 'factor(4*x^2-9)', 'expand((a+b)^3)',
    'solve(3*x+5=14,x)', 'limit(sin(3*x)/x,x,0)', 'diff(x^2*exp(x),x)',
    'int(3*x^2+2*x-4,x)', 'sum(k,k,1,100)', 'det([[3,4],[8,5]])',
    'inv([[1,1],[0,1]])', 'sin(pi/3)', 'cos(pi/2)',
    'ln(10.0)', 'log(100.0)', '12!',
    '15!', 'gcd(1230,4560)',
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


def replay(path, jobs):
    print(path)
    calc = Calc(path)
    pager = Pager()
    calc.u.hook_add(UC_HOOK_BLOCK, pager.span, begin=0x100000, end=0x4fffff)
    calc.u.hook_add(UC_HOOK_MEM_READ, pager.read, begin=0x100000, end=0x4fffff)
    # CAS initialization already translated allocator and soft-float blocks.
    # Discard those translations so the new hooks see their very first use.
    calc.u.ctl_flush_tb()
    results = []
    for index, expr in enumerate(jobs, 1):
        faults, reads = pager.faults, pager.reads
        results.append(calc.evaluate(expr))
        print('faults', pager.faults-faults, 'sector reads', pager.reads-reads)
        if index == 10:
            print('first 10 faults', pager.faults, 'sector reads', pager.reads)
    print('total faults', pager.faults, 'sector reads', pager.reads)
    return results


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    sets = parser.add_mutually_exclusive_group()
    sets.add_argument('--supplement', dest='jobs', action='store_const', const=SUPPLEMENT)
    sets.add_argument('--algebra', dest='jobs', action='store_const', const=ALGEBRA)
    sets.add_argument('--practice', dest='jobs', action='store_const', const=PRACTICE)
    parser.add_argument('--check', action='store_true', help='require identical output for each job')
    parser.add_argument('elf', nargs='+')
    args = parser.parse_args()
    if args.check and len(args.elf) < 2:
        parser.error('--check requires a baseline and a candidate ELF')
    jobs = args.jobs or JOBS
    reference = None
    for path in args.elf:
        outputs = replay(path, jobs)
        if reference is None:
            reference = outputs
        elif args.check:
            for expr, old, new in zip(jobs, reference, outputs):
                if old != new:
                    sys.exit(f'{path}: {expr}: {old!r} != {new!r}')
            print('PASS', len(jobs), 'identical Calc results')
