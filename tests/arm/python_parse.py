"""Differential ARM parser and VM stress suite (MicroPython v1.28.0 port).

Run with --baseline against the same-toolchain plain ELF. Capture line numbers,
rule IDs, interned IDs and normalized literal payloads before mp_compile. Unlike
the PythonKeys tests, this drives the embed API without UI, time or disk.
"""
import argparse
from collections import Counter
from hashlib import sha256
from pathlib import Path
import struct

from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2
from calc import Calc, word


def corpus():
    scripts = [
        '', '# comment\n', 'pass\n', 'print(6*7)\n',
        'print(1.125, 3**44, b"x", "x"*3)\n',
        'print("0123456789" "abcdefghij" "0123456789" "abcdefghij")\n',
        'def f(x,y=7):\n return x+y\nprint(f(2,y=5))\n',
        'def f(x,*a,**k):\n return x+k["u"]+a[0]\nprint(f(1,3,u=5))\n',
        'def f(x):\n return lambda y:x+y\nprint(f(7)(9))\n',
        'class B:\n def id(self): return 11\nprint(B().id())\n',
        'def deco(f): return f\n@deco\ndef f():return 1\nprint(f())\n',
        'n=2\nif n==1:\n print(0)\nelif n==2:\n print(1)\nelse:\n print(2)\n',
        'a=[1,2,3,4]\na[0],a[1]=a[1],a[0]\nprint(a[1:])\n',
        'd={x:x**2 for x in range(4)}\nprint(d[2])\n',
        'print([i for i in range(6) if i%2])\n',
        'print([(i,j) for i in range(2) for j in range(2)])\n',
        'i=0\nwhile i<3:\n i+=1\nelse:\n print(i)\n',
        'for i in range(5):\n if not i: continue\n if i>2: break\n print(i)\n',
        'def f():\n for i in range(3):\n  yield i\nprint(list(f()))\n',
        'try:\n raise ValueError("a")\nexcept ValueError as e:\n print(7)\nfinally:\n print(8)\n',
        'import math as m\nfrom math import cos\nprint(m.sin(0),cos(0))\n',
        'a=4\ndef f():\n global a\n a=3\nf()\nprint(a)\n',
        'print((1+\\\n 2)*3)\n', 'print(5)\r\nprint(2)\r\n',
        'x="""abc\ndef"""\nprint(x)\n',
        'print(5//0)\n', 'print(not_defined)\n', 'raise ValueError()\n',
        'a=1\nassert a==3\n', 'return\n', 'break\n', 'continue\n',
        'def f():\n  print(1)\n f()\n', 'from math import (\n sin, cos,\n)\nprint(cos(0))\n',
        'print(' + '(' * 18 + '7' + ')' * 18 + ')\n',
        '\n' * 8179 + 'print(3)\n', '#'*8192,
    ]
    for a in ('1', 'x', '-2', '0x13', '3.5', '(x+2)'):
        for op in ('+', '-', '*', '/', '//', '%', '**', '<<', '>>', '^', '|', '&',
                   '==', '<', '>=', '!=', 'and', 'or', 'in', 'not in', 'is', 'is not'):
            scripts.append('x=2\nprint(' + a + ' ' + op + ' 2)\n')
        for prefix, suffix in [('(', ')'), ('[', ',]'), ('{1:', '}[1]'),
                               ('(1,', ',)[1]'), ('-', ''), ('not ', ''),
                               ('', ' if x else 0'), ('(', ' + x) * 3')]:
            scripts.append('x=3\nprint(' + prefix + a + suffix + ')\n')
    # Every prefix, then single-token omissions, stray closers and doubled
    # separators. Deliberately retain malformed inputs, including valid prefixes.
    for source in ('a=(x+2)*4\nprint(a)\n', 'def f(x,y=2):\n return x+y\nprint(f(1))\n',
                   'if 2<4:\n print(2)\nelse:\n print(4)\n',
                   'print([x+1 for x in range(4) if x])\n',
                   'try:\n x=0\nexcept:\n x=2\nprint(x)\n'):
        for i in range(len(source)):
            scripts.append(source[:i])
            scripts.append(source[:i] + source[i+1:])
            scripts.append(source[:i] + (']' if i & 1 else ',') + source[i:])
    return list(dict.fromkeys(scripts))


class Port:
    def __init__(self, elf):
        c = self.c = Calc(elf)
        u, sym = self.u, self.sym = c.u, c.sym
        self.base = base = 0x4000000
        u.mem_map(base, 0x10000)
        self.heap = base + 0x4000
        self.write = base + 0x3000
        self.err = self.write + 0x100
        u.mem_write(self.write, b'\x70\x47')
        self.const_rule = bytes(u.mem_read(sym['rule_act_table'], 200)).index(0)
        self.types = {sym['mp_type_'+n]: n for n in ('float', 'int', 'str', 'bytes')}
        for addr, fn in [(self.write, self.output), (sym['mp_compile'], self.tree),
                         (sym['hp39_mpy_checkpoint'], self.step)]:
            u.hook_add(UC_HOOK_CODE, fn, begin=addr & ~1, end=addr & ~1)
        u.ctl_flush_tb()

    def output(self, u, pc, size, data):
        addr, n = u.reg_read(UC_ARM_REG_R1), u.reg_read(UC_ARM_REG_R2)
        assert n <= 8192
        self.stdout += u.mem_read(addr, n)

    def step(self, u, pc, size, data):
        self.polls += 1

    def tree(self, u, pc, size, data):
        def get(a):
            return self.c.read32(a)
        # Iterative parse-tree traversal, not a native address comparison.
        digest = sha256()
        work = [get(u.reg_read(UC_ARM_REG_R0))]
        visited = 0
        while work:
            node = work.pop()
            visited += 1
            assert visited < 65536
            if not node or node & 3:
                digest.update(b'L' + word(node))
                continue
            assert self.heap <= node < self.heap + self.arena
            k = get(node + 4)
            n = k >> 8
            assert n < 8192
            digest.update(b'N' + u.mem_read(node, 8))
            if k & 255 != self.const_rule:
                work.extend(get(node + 8 + 4 * i) for i in reversed(range(n)))
                continue
            assert n == 1
            item = get(node + 8)
            if item & 3:
                digest.update(b'I' + word(item))
                continue
            kind = self.types[get(item)]
            digest.update(kind.encode())
            if kind == 'float':
                digest.update(u.mem_read(item + 8, 8))
            elif kind == 'int':
                digest.update(word(get(item + 4) & 1))
                digest.update(u.mem_read(get(item + 12), 2 * get(item + 8)))
            else:
                digest.update(u.mem_read(get(item + 12), get(item + 8)))
        self.trees.append((visited, digest.hexdigest()))

    def execute(self, source, arena):
        binary = source.encode()
        assert len(binary) <= 8192
        self.stdout, self.trees, self.polls, self.arena = bytearray(), [], 0, arena
        u = self.u
        u.mem_write(self.base, binary + b'\0')
        u.mem_write(self.err, word(0xffffffff))
        guard = b'\xa5' * 16
        for pos in (self.heap - 16, self.heap + arena):
            u.mem_write(pos, guard)
        args = struct.pack('<6I', 0, self.write | 1, 0, 0, 0, self.err)
        status = self.c.call(self.sym['hp39_mpy_run'], self.base, len(binary),
                             self.heap, arena, stack=args)
        for pos in (self.heap - 16, self.heap + arena):
            assert bytes(u.mem_read(pos, 16)) == guard
        line = self.c.read32(self.err)
        assert status in (0, 1) and 0 <= line <= 8192 and self.polls > 0
        if source == 'print(6*7)\n':
            assert status == 0 and bytes(self.stdout) == b'42\n'
        return status, line, bytes(self.stdout), self.polls, tuple(self.trees)


def predictive_guards(port):
    """Derive FIRST independently by fixed point from the running interpreter.
    No child in this pinned grammar can start with an optional rule.
    Unreferenced roots are deliberately left at the ordinary interpreter."""
    u, sym = port.u, port.sym
    n = 163
    leads = bytes(u.mem_read(sym['hp39_first_token'], n))
    actions = bytes(u.mem_read(sym['rule_act_table'], n))
    offsets = bytes(u.mem_read(sym['rule_arg_offset_table'], n))
    args = struct.unpack('<420H', u.mem_read(sym['rule_arg_combined_table'], 840))
    rows = []
    at = 0
    for i, (action, off) in enumerate(zip(actions, offsets)):
        kind = action & 0x30
        if not action:
            assert not off and not leads[i]
            rows.append(())
            continue
        assert kind in (0x10, 0x20, 0x30) and off == at % 256
        cnt = 1 + (action & 1) if kind == 0x30 else action & 15
        assert cnt > 0 and at + cnt <= len(args)
        rows.append(args[at:at + cnt] if kind == 0x10 else args[at:at + 1])
        at += cnt
    assert at == 420
    assert all(x >> 12 in (1, 2, 3) for x in args)
    refs = {x & 4095 for x in args if x >> 12 != 1}
    assert len(refs) == 159 and max(refs) < n
    first = [set() for _ in actions]
    for _ in range(n):
        more = False
        for i in sorted(refs):
            assert rows[i]
            prior = len(first[i])
            for val in rows[i]:
                arg, mode = val & 4095, val >> 12
                if mode == 1:
                    assert 0 < arg < 128
                    first[i].add(arg)
                else:
                    assert mode == 2 and arg in refs
                    first[i].update(first[arg])
            more |= prior != len(first[i])
        if not more:
            break
    else:
        raise AssertionError('non-converging grammar')
    packed = {}
    for i, lead in enumerate(leads):
        if i not in refs:
            assert not lead
        elif len(first[i]) == 1:
            assert lead in first[i]
        else:
            assert len(first[i]) >= 2 and lead >= 128
            assert packed.setdefault(lead, first[i]) == first[i]
    assert len(packed) == 33 and len({frozenset(x) for x in packed.values()}) == 33
    for code, members in packed.items():
        for tok in range(128):
            assert port.c.call(sym['hp39_first_member'], code, tok) == (tok in members), (code, tok)
    print('PASS FIRST', len(refs), 'rules reached,', at, 'arguments,', len(packed)*128,
          'compiled membership checks', flush=True)


def guards(port):
    """Verify every shortcut against the upstream argument tables in the ELF."""
    u, sym = port.u, port.sym
    if 'hp39_first_token' not in sym:
        return
    if "hp39_first_member" in sym:
        return predictive_guards(port)
    n = 163  # Number of rules in the pinned HP39 v1.28.0 grammar.
    actions = bytes(u.mem_read(sym['rule_act_table'], n))
    leads = bytes(u.mem_read(sym['hp39_first_token'], n))
    offsets = bytes(u.mem_read(sym['rule_arg_offset_table'], n))
    start = sym['rule_arg_combined_table']
    at = 0
    for action, offset, lead in zip(actions, offsets, leads):
        if not action:  # constant placeholder
            assert not lead
            continue
        assert offset == at % 256
        first, = struct.unpack('<H', u.mem_read(start + 2 * at, 2))
        kind = action & 0x30
        literal = kind == 0x20 and first & 0xf000 == 0x1000
        assert lead == ((first & 0xfff) if literal else 0)
        if kind == 0x30:
            at += 1 + (action & 1)
        else:
            at += action & 0xf
    assert at == 420 and sum(bool(t) for t in leads) > 30
    print('PASS', n, 'rules,', at, 'arguments,', sum(bool(t) for t in leads),
          'provable first-token guards', flush=True)


def check(path, baseline, limit=None):
    a, b = Port(path), Port(baseline) if baseline else None
    guards(a)
    examples = corpus()[:limit]
    for arena in (16384, 24576):
        counts = Counter()
        digest = sha256()
        for i, script in enumerate(examples):
            try:
                result = a.execute(script, arena)
                if b:
                    oracle = b.execute(script, arena)
                    assert result == oracle, (result, oracle)
            except Exception as e:
                raise AssertionError((i, script[:128])) from e
            counts['ok' if result[0] == 0 else 'exception'] += 1
            counts['trees'] += len(result[-1])
            counts['nodes'] += sum(n for n, _ in result[-1])
            digest.update(repr(result).encode())
        print('PASS', arena, len(examples), dict(counts), digest.hexdigest(), flush=True)


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    p.add_argument('elf', type=Path)
    p.add_argument('--baseline', type=Path)
    p.add_argument('--limit', type=int)
    args = p.parse_args()
    check(args.elf, args.baseline, args.limit)

