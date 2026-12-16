"""Regenerate the 66-row, capacity-aware System text order. No device access.

Use an ordinary GCC 10.3.1 or 14.2.1 System directory, compiled with
HP39_PROFILE_VROM=OFF and HP39_ENABLE_AUDITED_SQRT_STREAM=OFF.
Set PYTHONPATH=tests/arm:build/arm-sim and invoke, for example:
  python3 -B tools/vrom_balanced.py build/ordinary/System --check Script/vrom-gcc10.ld
Use --output NEWFILE to review a new profile; it never overwrites a file.
Training (including one known singular matrix) is separate from regression
tests. Changing a profile still requires a same-object re-link and ARM tests.
"""
import argparse
import gc
import hashlib
import re
from array import array
from collections import Counter
from pathlib import Path

from elftools.elf.elffile import ELFFile

import vrom_workflow as flow

TRAIN = {
    'arith': ['8*7-19','1/8+2/7','(3+4)^3/81','(2^57-1)/19'],
    'root': ['sqrt(45)+sqrt(20)','3^25','gcd(46728,1680)','48!'],
    'numeric': ['cos(pi/6)','~sin(0.35)+cos(0.45)','~ln(4.9)','~exp(-1.25)'],
    'solve': ['solve(5*x-16=4,x)','solve(x^2-7*x+10,x)','solve(x^3-4*x,x)','solve(x^4-10*x^2+9,x)'],
    'pair': ['solve([2*x+y=8,x-y=1],[x,y])','solve([x^2+y^2=13,2*x^2-y^2=-1],[x,y])',
             'solve([x^2+y^2=17,x+y=5],[x,y])','solve([x^2+y^2=13,x*y=6],[x,y])'],
    'simplify': ['simplify((x^3-27)/(x-3))','simplify((x^2-9)/(x^2+6*x+9))',
                 'simplify(1-cos(x)^2)','simplify((x+3)*(x-3)-x^2)'],
    'factor': ['factor(x^2+7*x+12)','factor(9*x^2-16*y^2)','factor(x^4-16)','factor(x^3+8)'],
    'expand': ['expand((x+3)^4)','expand((2*x+y)^3)','expand((x-1)*(y+2))','expand((x+y+1)^3)'],
    'diff': ['diff(x^5+5*x^3+4*x,x)','diff(x^2*cos(x),x)','diff(ln(3*x^2+1),x)','diff(sqrt(x^2+4),x)'],
    'int': ['int(x^3-3*x+1,x)','int(x*cos(x),x)','int(1/(x^2+9),x)','int(sqrt(4-x^2),x,0,2)'],
    'limit': ['limit(sin(2*x)/x,x,0)','limit((exp(2*x)-1)/x,x,0)','limit((x^3-1)/(x-1),x,1)','limit((1-cos(4*x))/x^2,x,0)'],
    'sum': ['sum(k^2,k,1,50)','sum(1/k,k,1,7)','sum(2^k,k,1,9)','~sum(ln(x),x,1,60)'],
    'rref': ['rref([[1,2,0],[2,0,3]])','rref([[1/3,1,4],[4,2/5,5]])',
             'rref([[sqrt(2),sqrt(5),1],[1,3,5]])','~rref([[2,3,1],[7,0,4],[1,3,1]])'],
    'det': ['det([[5,2],[7,1]])','det([[4,2,1],[3,5,6],[7,8,4]])','det([[1/2,3],[2,1/5]])','det([[x,3],[1,x]])'],
    'inv': ['inv([[2,1],[1,3]])','inv([[3,4,7],[2,1,2],[1,3,5]])','inv([[2,1/2],[3,1]])','~inv([[11,6],[3,5]])']
}
TRAIN_UI = {
    'editor':'7 SLASH 1 1 ENTER . . F3 F3 PLUS 4 ENTER . .',
    'history':' '.join(str(i)+' TIMES 2 ENTER . .'for i in (2,4,6,8))+' UP UP UP DOWN DOWN',
    'plot':'SYMB DOWN X X2 ENTER . . PLOT . . RIGHT LEFT NUM DOWN UP',
    'surface':'@surface',
    'pyedit':'@pyedit',
    'python':'@python'
}

BASE = 0x100000
LIMIT = 0x500000


def ui_run(elf, item):
    if not item.startswith('@'):
        return flow.desktop(elf, item)
    if item == '@surface':
        s = flow.Surface(elf, direct=True)
        flow.Counter(s.c)
        pic = s.settle()
        for key in ('UP', 'DOWN', 'UP', 'RIGHT'):
            s.tick(key)
        assert s.image() != pic
        return s.finish()
    text, keys, target = {
        '@python': (b'print(2+5)\n', 'DOWN F5', b'7'),
        '@pyedit': (b'# line\n' * 72 + b'print(3*9)\n',
                    'DOWN ENTER F1 SH DOWN UP DOWN UP F5', b'27')
    }[item]
    editor = flow.PythonKeys(elf, {'/a.py': text})
    flow.Counter(editor.c)
    for key in keys.split():
        editor.tick(key)
    assert editor.execute().strip() == target
    return editor.finish()


def sections(linkmap):
    """Live inputs, including ownership; do not guess a symbol's section."""
    pattern = r'^ (\.\S+)\s+(0x[0-9a-f]+)\s+(0x[0-9a-f]+)\s+([^\n]+)'
    rows = sorted((int(a, 16), int(size, 16), name, owner.strip())
                  for name, a, size, owner in re.findall(pattern, linkmap.read_text(), re.M)
                  if BASE <= int(a, 16) < LIMIT)
    ends = [a + n for a, n, k, _ in rows if k == '.v4_bx']
    assert len(ends) == 1 and ends[0] >= BASE + 16384
    counts = Counter(k for _, n, k, _ in rows if n)
    entries = [(0, 0, '', '')]
    relocatable = set()
    at = array('H', [0]) * ((LIMIT - BASE) // 2)
    end = BASE
    for a, n, name, owner in rows:
        if not n or not name.startswith('.text'):
            continue
        assert a >= end and not a % 2 and n <= 32768 and len(entries) < 65535
        end = a + n
        i = len(entries)
        entries.append((a, n, name, owner))
        p = (a - BASE) // 2
        at[p:p + (n + 1) // 2] = array('H', [i]) * ((n + 1) // 2)
        if (counts[name] == 1 and a >= ends[0] and
                re.fullmatch(r'\.text\.[A-Za-z0-9_.$]+', name) and
                'libmicropython_hp39.a' not in owner and owner != 'linker stubs' and
                name not in ('.text.mp_div', '.text.mp_prime_miller_rabin', '.text.__stub') and
                not name.startswith('.text.s_mr_fast32')):
            relocatable.add(i)
    assert len(at) == (LIMIT - BASE) // 2 and len(relocatable) > 5000
    return entries, relocatable, at


def compiler(system, entries):
    cache = (system.parent / 'CMakeCache.txt').read_text()
    for option in ('HP39_PROFILE_VROM', 'HP39_ENABLE_AUDITED_SQRT_STREAM'):
        if option + ':BOOL=OFF\n' not in cache:
            raise ValueError('Regenerate from an ordinary build with ' + option + '=OFF')
    with (system / 'sys.elf').open('rb') as file:
        elf = ELFFile(file)
        assert elf['e_machine'] == 'EM_ARM' and elf['e_entry'] == BASE
        note = elf.get_section_by_name('.comment').data()
        match = [v for v, text in [(10, b' 10.3.1 '), (14, b' 14.2.1 ')] if text in note]
        if len(match) != 1:
            raise ValueError('Unmeasured toolchain')
        symbols = {(s.name, s['st_value'] & ~1)
                   for s in elf.get_section_by_name('.symtab').iter_symbols()
                   if s['st_info']['type'] == 'STT_FUNC'}
    # A stale map can otherwise appear to produce a valid script.
    addresses = {(k[6:], a) for a, _, k, _ in entries if k.startswith('.text.')}
    assert len(addresses & symbols) > 5000
    for name in ('mp_div', 'mp_prime_miller_rabin', '_malloc_r', '_free_r'):
        assert len([a for k, a in addresses & symbols if k == name]) == 1, name
    return match[0]


class Trace(flow.Counter):
    """Count each reached halfword once per job; also count code literal loads."""
    last = entries = at = None

    def __init__(self, calc):
        self.hits = Counter()
        self.cover = Counter()
        self.seen = set()
        Trace.last = self
        super().__init__(calc)

    def block(self, u, a, n, extra):
        self.blocks += 1
        self.span(u, a, n, extra)
        i = self.at[(a - BASE) >> 1]
        if not i:
            return
        self.hits[i] += 1
        if (a, n) not in self.seen:
            self.seen.add((a, n))
            start, size, _, _ = self.entries[i]
            length = min(a + n, start + size) - a
            assert length > 0 and not a % 2
            self.cover[i] |= ((1 << ((length + 1) // 2)) - 1) << ((a - start) // 2)

    def read(self, u, kind, a, n, value, extra):
        self.span(u, a, n, extra)
        i = self.at[(a - BASE) >> 1]
        if i:
            self.hits[i] += 1


def train(elf, eligible):
    scenarios, domains, weight = Counter(), Counter(), Counter()
    compact = 0
    rows = [(d, expr, False) for d, items in enumerate(TRAIN.values()) for expr in items]
    assert len(rows) == 60 and all(len(t) == 4 for t in TRAIN.values())
    rows.extend((d, item, True) for d, item in enumerate(TRAIN_UI.values(), len(TRAIN)))
    assert len(rows) == 66
    previous = flow.Counter
    flow.Counter = Trace
    try:
        for bit, (family, item, ui) in enumerate(rows):
            if ui:
                ui_run(elf, item)
            else:
                result = flow.calc_case(elf, item.lstrip('~'), item.startswith('~'))['result']
                if item == TRAIN['inv'][1]:
                    assert result == (4, '["Not invertible Error: Bad Argument Value"]', '')
                else:
                    assert result[0] == 0, (item, result)
            t = Trace.last
            assert t and t.hits
            if not ui and sum(2 * x.bit_count() for x in t.cover.values()) <= 17 * 1024:
                compact |= 1 << bit
            for section, count in t.hits.items():
                if section in eligible:
                    scenarios[section] |= 1 << bit
                    domains[section] |= 1 << family
                    weight[section] += (4 if ui else 1) * count.bit_length()
            Trace.last = None
            del t
            gc.collect()
    finally:
        flow.Counter = previous
        Trace.last = None
    return scenarios, domains, weight, compact


def generate(system):
    entries, eligible, index = sections(system / 'sys.map')
    gcc = compiler(system, entries)
    Trace.entries, Trace.at = entries, index
    try:
        scenario, domains, weight, compact = train(system / 'sys.elf', eligible)
    finally:
        Trace.entries = Trace.at = None

    def priority(i):
        # Protect short arithmetic from cyclic eviction at the 128/10 slot
        # boundary. Inside a tier, group by exact co-use, not cycle totals.
        mask = scenario[i]
        small = mask & compact
        lead = (-small.bit_count(), small) if gcc == 14 else (not small,)
        active = mask.bit_count() + 3 * (mask >> 60).bit_count()
        breadth = domains[i].bit_count()
        a, size, _, _ = entries[i]
        density = weight[i] * 1024 // max(16, size)
        return lead + (-((breadth + 3) // 4), domains[i], -active, mask, -density, a)

    names = [entries[i][2] for i in sorted(scenario, key=priority)]
    assert compact and len(names) == len(set(names)) and len(names) > 500
    return gcc, ''.join('        *(' + name + ')\n' for name in names).encode('ascii')


if __name__ == '__main__':
    if not __debug__:
        raise SystemExit('Run without -O: consistency checks are required')
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('system', type=Path)
    target = parser.add_mutually_exclusive_group(required=True)
    target.add_argument('--check', type=Path)
    target.add_argument('--output', type=Path)
    args = parser.parse_args()
    gcc, order = generate(args.system)
    if args.check:
        if order != args.check.read_bytes():
            raise SystemExit('Profile differs; inspect and re-run controls before promotion')
    else:
        with args.output.open('xb') as file:
            file.write(order)
    print('GCC', gcc, order.count(b"\n"), 'sections', hashlib.sha256(order).hexdigest())
