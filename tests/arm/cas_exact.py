"""Linked ARM CalcEngine exact recurrences, finite sums and real radicals.

Checks the actual printed expression against an independent exact oracle, not
merely another invocation of normal()/subst() on the same CAS.  No eval().
For workload counts: --bench, or --bench --long for the slow opt38 0..100 sum.
"""
import argparse
import ast
from fractions import Fraction as Q
from math import gcd
from random import Random

from unicorn import UC_HOOK_BLOCK, UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_LR, UC_ARM_REG_PC, UC_ARM_REG_R0
from numeric import Calc, ENGINE, answer, begin, take

PREFIX = 'rsolve(u(n+2)=u(n+1)+u(n),u(n),'
FIB = PREFIX + '[u(0)=0,u(1)=1])'
SHIFTED = PREFIX + '[u(1)=1,u(2)=1])'
RAD = '1/(sqrt(2)+sqrt(3)+sqrt(5))'


# A sparse sum of rational multiples of square-free roots. Unlike the ARM
# implementation this uses no fixed-width limbs, field mask or conjugate
# elimination. Only one quadratic denominator is needed to read the results.
def scalar(n):
    return {1: Q(n)} if n else {}


def root(n):
    assert n > 0
    p, coeff = 2, 1
    while p*p <= n:
        while n % (p*p) == 0:
            n //= p*p
            coeff *= p
        p += 1
    return {n: Q(coeff)}


def add(x, y):
    z = dict(x)
    for k, v in y.items():
        z[k] = z.get(k, 0) + v
        if not z[k]:
            del z[k]
    return z


def mul(x, y):
    z = {}
    for p, a in x.items():
        for q, b in y.items():
            g = gcd(p, q)
            z = add(z, {p*q//(g*g): a*b*g})
    return z


def inv(x):
    adj = {k: (v if k == 1 else -v) for k, v in x.items()}
    prod = mul(x, adj)
    assert set(prod) == {1}, (x, prod)
    return {k: v/prod[1] for k, v in adj.items()}


def literal(x):
    if not x:
        return 0
    assert set(x) == {1} and x[1].denominator == 1, x
    return int(x[1])


def value(t, env):
    if isinstance(t, ast.Constant) and type(t.value) is int:
        return scalar(t.value)
    if isinstance(t, ast.Name):
        return scalar(env[t.id])
    if isinstance(t, ast.UnaryOp) and isinstance(t.op, ast.USub):
        return mul(scalar(-1), value(t.operand, env))
    if (isinstance(t, ast.Call) and isinstance(t.func, ast.Name) and
            t.func.id == 'sqrt' and len(t.args) == 1 and not t.keywords):
        return root(literal(value(t.args[0], env)))
    if isinstance(t, ast.BinOp):
        a, b = value(t.left, env), value(t.right, env)
        if isinstance(t.op, ast.Add):
            return add(a, b)
        if isinstance(t.op, ast.Sub):
            return add(a, mul(scalar(-1), b))
        if isinstance(t.op, ast.Mult):
            return mul(a, b)
        if isinstance(t.op, ast.Div):
            return mul(a, inv(b))
        if isinstance(t.op, ast.Pow):
            k = literal(b)
            if k < 0:
                a, k = inv(a), -k
            z = scalar(1)
            for _ in range(k):
                z = mul(z, a)
            return z
    raise AssertionError(ast.dump(t))


def tree(text):
    return ast.parse(text.replace('^', '**'), mode='eval').body


def check(text, terms, name='n', **params):
    t = tree(text)
    if isinstance(t, ast.List):
        assert len(t.elts) == 1, text
        t = t.elts[0]
    for k, expected in terms.items():
        got = value(t, {**params, name: k})
        assert got == scalar(expected), (text, k, got, expected)


def seq(a, b, c, u, v, start=-3, end=13):
    t = {0: Q(u), 1: Q(v)}
    for k in range(2, end):
        t[k] = a*t[k-1] + b*t[k-2] + c
    for k in range(-1, start-1, -1):
        t[k] = (t[k+2] - a*t[k+1] - c)/b
    return t


def recurrence(path):
    c = Calc(path)
    rng = Random(3901)
    f = seq(1, 1, 0, 0, 1)
    for i, j in [(0,1), (1,2), (2,1), (1,3), (1,5), (2,4), (5,7), (-1,0), (-2,3)]:
        check(answer(c, PREFIX+f'[u({i})={f[i]},u({j})={f[j]}])'), f)
    check(answer(c, FIB.replace('n', 'x')), f, 'x')
    for eqn in ('u(n+1)=u(n)+u(n-1)', 'u(n)=u(n-1)+u(n-2)', '2*u(n+2)=2*(u(n+1)+u(n))'):
        check(answer(c, FIB.replace('u(n+2)=u(n+1)+u(n)', eqn)), f)
    for last in (1, Q(7, 2)):
        check(answer(c, PREFIX+f'[u(0)=9/2,u(1)={last}])'), seq(1, 1, 0, Q(9, 2), last))

    # Both resonances, repeated and distinct roots, mixed signs, shifts,
    # fractional origin and constant forcing. Generate constraints from
    # direct forward/backward iteration, not the characteristic equation.
    pairs = [(2,-1), (3,-2), (4,-4), (-4,-4), (-3,-2), (0,4),
             (1,1), (2,1), (-3,3), (4,5), (-1,2), (3,1)]
    count = 0
    for a, b in pairs:
        for k in range(12):
            u, v, d = (Q(rng.randint(-8,8), rng.randint(1,3)) for _ in range(3))
            t = seq(a, b, d, u, v)
            i = rng.randint(-2, 2)
            j = i + (1 if a == 0 else rng.randint(1, 3))
            if k & 1:
                i, j = j, i
            expr = (f'rsolve(u(n+2)=({a})*u(n+1)+({b})*u(n)+({d}),u(n),'
                    f'[u({i})={t[i]},u({j})={t[j]}])')
            got = answer(c, expr)
            try:
                check(got, t)
            except Exception:
                print(expr, got)
                raise
            count += 1
    print('PASS', count, 'exact 16-term recurrence checks plus shifted and fractional controls')


def fallbacks(path):
    c = Calc(path)
    # Non-constant forcing and a repeated/missing constraint use Giac.
    for expr, first, step in (
        ('rsolve(u(n+1)=2*u(n)+3,u(n),u(0)=1)', 1, lambda n, v: 2*v+3),
        ('rsolve(u(n+1)=u(n)-3,u(n),u(0)=5)', 5, lambda n, v: v-3),
        ('rsolve(u(n+1)=2*u(n)+n,u(n),u(0)=1)', 1, lambda n, v: 2*v+n),
        ('rsolve(u(n+1)=u(n)+n^2,u(n),u(0)=0)', 0, lambda n, v: v+n*n),
    ):
        t = {0: first}
        for k in range(12):
            t[k+1] = step(k, t[k])
        check(answer(c, expr), t)
    check(answer(c, PREFIX+'[u(0)=0,u(1)=1,u(2)=1])'), seq(1, 1, 0, 0, 1))
    for expr in (PREFIX+'[u(0)=0,u(0)=1])', PREFIX+'[u(0)=0,u(1)=1,u(2)=2])',
                 'rsolve(u(n+2)=u(n+1),u(n),[u(0)=3,u(1)=2])',
                 'rsolve(u(n+2)=4*u(n),u(n),[u(0)=1,u(2)=3])'):
        assert answer(c, expr) == '[]', expr
    free = answer(c, 'rsolve(u(n+2)=4*u(n),u(n),[u(0)=1,u(2)=4])')
    for x in (0, 5):
        check(free, seq(0, 4, 0, 1, x), rsolve_x1=x)
    assert 'Bad Argument' in answer(c, FIB.replace(',u(n),', ',u(x),'), status=4)
    # Complex roots use Giac; substitution here is a compatibility check,
    # not the independent radical oracle used for the real cases.
    for k, expected in enumerate((1, 0, -1, 0)):
        answer(c, 'rsolve(u(n+2)=-u(n),u(n),[u(0)=1,u(1)=0])')
        assert answer(c, f'normal(subst(ans[0],n,{k}))') == str(expected)
    print('PASS forced, dependent, overdetermined, complex and invalid recurrences')


def sums(path):
    c = Calc(path)
    f = seq(1, 1, 0, 0, 1, end=1001)
    for lo, hi in ((0,0), (1,1), (0,10), (1,30), (17,100), (0,1000)):
        answer(c, SHIFTED)
        assert answer(c, f'sum(ans[0],n,{lo},{hi})') == str(sum(f[j] for j in range(lo,hi+1)))
    answer(c, FIB)
    assert answer(c, 'sum(ans,n,0,10)') == '[143]'
    for lo in (0, 3):
        answer(c, FIB)
        check(answer(c, f'sum(ans[0],n,{lo},m)'),
              {k: sum(f[j] for j in range(lo,k+1)) for k in range(lo,14)}, 'm')
    # Replacing Ans must not reuse a previous match or a stale index.
    answer(c, '[2^n+3^n+5]')
    assert answer(c, 'sum(ans[0],n,0,20)') == str(sum(2**j+3**j+5 for j in range(21)))
    answer(c, '[2]')
    assert answer(c, 'sum(ans[0],n,0,20)') == '42'
    for q in (Q(1,2), Q(3,2), Q(-2), Q(2)):
        for lo, hi in ((0,5), (3,40)):
            expr = f'sum(({q})^k,k,{lo},{hi})'
            assert Q(answer(c, expr)) == sum(q**j for j in range(lo,hi+1)), expr
    assert answer(c, 'sum((2^k+3^k)/2,k,1,20)') == '2616136875'
    for p in range(1,7):
        check(answer(c, f'sum(k^{p},k,1,n)'), {n: sum(j**p for j in range(1,n+1)) for n in range(12)})
        for lo, hi in ((-21,33), (1,1000), (2147483644,2147483647), (-2147483647,-2147483644)):
            expr = f'sum((k+1)^{p},k,{lo},{hi})'
            assert int(answer(c, expr)) == sum((k+1)**p for k in range(lo,hi+1)), expr
    for expr, expected in (('sum(k,k,1,pi)', '6'), ('sum(k^6,k,3,1)', '-64'),
                           ('sum((k+1)^2,k,1,9,2)', '220'), ('n:=9', '9'),
                           ('sum(k^6,k,1,n)', '978405'), ('sum(2^k,k,0,n)', '1023')):
        assert answer(c, expr) == expected, expr
    assert 'Pole' in answer(c, 'sum(1/k,k,-1,1)', status=4)
    assert 'undef' in answer(c, 'sum(0^k,k,0,10)', status=4)
    print('PASS prefix/Ans, geometric, polynomial, symbolic limits, poles and extreme endpoints')


def radicals(path):
    c = Calc(path)
    for denominator in ('sqrt(2)+sqrt(3)', '1-sqrt(5)', 'sqrt(2)+sqrt(3)+sqrt(5)',
                        'sqrt(2)+sqrt(3)+sqrt(5)+sqrt(7)', '2*sqrt(3)+sqrt(6)-3/2'):
        for cmd in ('simplify', 'normal'):
            expr = f'{cmd}(1/({denominator}))'
            v = value(tree(answer(c, expr)), {})
            assert mul(v, value(tree(denominator), {})) == scalar(1), expr
    for sign in ('+', '-'):
        r = answer(c, f'simplify(sqrt(5{sign}2*sqrt(6)))')
        assert value(tree(r), {}) == value(tree(f'sqrt(3){sign}sqrt(2)'), {})
    for p in (2, 3, 6, 13):
        text = f'(sqrt(2)+sqrt(3))^{p}'
        assert value(tree(answer(c, f'simplify({text})')), {}) == value(tree(text), {})
    # Outside the real bounded field: do not guess a square root or sign.
    for expr, expected in (('sqrt(x^2)', 'abs(x)'), ('sqrt(12)*sqrt(-3)', '6*i'),
                           ('sqrt(5+sqrt(6))', 'sqrt(sqrt(6)+5)'),
                           ('sqrt(100000001)-10000', 'sqrt(100000001)-10000'),
                           ('1/(sqrt(2)*sqrt(3)-sqrt(6))', 'infinity')):
        assert answer(c, f'simplify({expr})') == expected, expr
    print('PASS rationalisation, denesting, principal signs and unsupported radicals')


def pivots(path):
    c = Calc(path)
    z = '(sqrt(5)+1)*(sqrt(5)-1)-4'
    other = 'sqrt(2)*sqrt(3)-sqrt(6)'
    for zero in (z, other, '(sqrt(2)+sqrt(3))^2-5-2*sqrt(6)', '2+sqrt(8)-2*(sqrt(2)+1)'):
        for rows in ((f'({zero})*x+y=1', 'x+y=3'), ('x+y=3', f'({zero})*x+y=1')):
            assert answer(c, f'linsolve([{rows[0]},{rows[1]}],[x,y])') == '[2,1]'
    # The augmented column matters even if both first entries are hidden zeros.
    for left, right, free in ((f'({z})*x+y', f'({other})*x+2*y', '[x,1]'),
                              ('y', f'({z})*x+2*y', '[x,1]'),
                              ('x+y', '2*x+2*y', '[-y+1,y]'),
                              ('x+y', f'(2+({z}))*x+2*y', '[-y+1,y]')):
        for rhs, expected in ((2, free), (3, '[]')):
            for rows in (f'{left}=1,{right}={rhs}', f'{right}={rhs},{left}=1'):
                assert answer(c, f'linsolve([{rows}],[x,y])') == expected, rows
    for p in ('((sqrt(5)+1)*(sqrt(5)-1)-3)/1000000000', 'sqrt(100000001)-10000',
              '(sqrt(2)+sqrt(3))^14'):
        solution = tree(answer(c, f'linsolve([({p})*x+y=1,x+y=3],[x,y])'))
        x, y = (value(t, {}) for t in solution.elts)
        assert x and add(x, y) == scalar(3) and add(mul(x, value(tree(p), {})), y) == scalar(1), p
    print('PASS hidden zeros, both row orders, exact dependence and small nonzero pivots')


def abort(c, expr, symbol, hit, dec=False):
    # Stop inside the requested worker function, switch to the real UI
    # abort call, then resume the worker at the exact intercepted instruction.
    begin(c, expr, dec)
    u, seen = c.u, 0
    entry, = [v for k, v in c.sym.items() if symbol in k]

    def pause(uc, addr, size, data):
        nonlocal seen
        seen += 1
        if seen == hit:
            uc.emu_stop()

    hook = u.hook_add(UC_HOOK_CODE, pause, begin=entry & ~1, end=entry & ~1)
    u.ctl_flush_tb()
    u.context_restore(c.saved)
    u.reg_write(UC_ARM_REG_R0, 1)
    u.emu_start(u.reg_read(UC_ARM_REG_LR), c.sym['xQueueSemaphoreTake'] & ~1, timeout=15_000_000)
    assert seen == hit, (expr, symbol, hit, seen)
    paused = u.context_save()
    pc = u.reg_read(UC_ARM_REG_PC)
    u.hook_del(hook)
    c.call(c.sym['_ZN10CalcEngine12abortCurrentEv'], ENGINE)
    u.context_restore(paused)
    c.worker(pc | (entry & 1))
    assert take(c)[0] == 2, expr


def bindings(path):
    c = Calc(path)
    f = seq(1, 1, 0, 0, 1)
    for name in ('n', 'u', 'rsolve_x0', 'rsolve_x1'):
        assert answer(c, name+':=9') == '9'
    for dec in (False, True):
        check(answer(c, SHIFTED, dec), f)
        assert answer(c, 'sum(ans[0],n,0,30)') == '2178308'
        assert answer(c, '3/7', dec) == ('0.428571428571' if dec else '3/7')
    assert answer(c, 'u') == '9'
    answer(c, 'u(x):=x^2')
    check(answer(c, FIB), f)
    assert answer(c, 'u(3)') == '9'
    assert answer(c, '42') == '42'
    abort(c, SHIFTED, 'hpRecRowE', 2, True)
    assert answer(c, 'ans') == '42'
    # A free parameter forces the original solver, with live rsolve_x* names.
    symbolic = PREFIX + '[u(1)=1,u(2)=a])'
    abort(c, symbolic, '9_seqsolveER', 1)
    assert answer(c, 'ans') == '42'
    abort(c, 'simplify('+RAD+')', 'hp_radical4readE', 3)
    assert answer(c, 'ans') == '42'
    check(answer(c, SHIFTED), f)
    abort(c, 'sum(ans[0],n,0,100)', 'hp_series3nthE', 1)
    assert answer(c, 'sum(ans[0],n,0,10)') == '143'
    for name in ('n', 'u(3)', 'rsolve_x0', 'rsolve_x1'):
        assert answer(c, name) == '9'
    check(answer(c, symbolic), seq(1, 1, 0, 2, 1), a=3)
    assert answer(c, '3/7', True) == '0.428571428571'
    print('PASS formal index, generated names, DEC, mid-operation abort and recovery')


def large_root(path):
    """Separate diagnostic: generic Giac (including opt38) can fail this."""
    c = Calc(path)
    query = 'linsolve([((sqrt(2)+sqrt(3))^13)*x+y=1,x+y=3],[x,y])'
    result = answer(c, query)
    x, y = (value(t, {}) for t in tree(result).elts)
    residual = add(add(x,y),scalar(-3))
    print('generic p=13 probe:', result, 'x+y-3 =', answer(c, 'normal(ans[0]+ans[1]-3)'))
    assert not residual, (query, result, residual)


def measure(path, long):
    class Counter(Calc):
        def run(self, addr, stop):
            # The opt38 0..100 job can exceed the normal 15-second timeout.
            self.u.emu_start(addr, stop, timeout=240_000_000)
            assert self.u.reg_read(UC_ARM_REG_PC) == stop, 'timeout'

    jobs = [FIB, 'sum(ans[0],n,0,10)', FIB, 'sum(ans[0],n,0,30)']
    if long:
        jobs.extend((FIB, 'sum(ans[0],n,0,100)'))
    jobs.extend((FIB, 'sum(ans[0],n,0,m)', SHIFTED,
                 'sum(k^6,k,1,1000)', 'sum((k+1)^2,k,1,1000)',
                 'sum(k^2,k,1,n)', 'sum(2^k,k,0,60)',
                 'simplify('+RAD+')', 'normal('+RAD+')',
                 'simplify(1/(sqrt(2)+sqrt(3)+sqrt(5)+sqrt(7)))'))
    c = Counter(path)
    blocks = 0

    def count(*args):
        nonlocal blocks
        blocks += 1

    c.u.hook_add(UC_HOOK_BLOCK, count)
    c.u.ctl_flush_tb()
    for expr in jobs:
        blocks = 0
        result = answer(c, expr)
        used = len(c.u.mem_read(c.stack, 28672).lstrip(b'\xa5'))
        print(blocks, 'blocks, cumulative worker stack', used, expr, '=>', result, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--bench', action='store_true', help='measure only (also works on opt38)')
    parser.add_argument('--long', action='store_true', help='include the opt38 365M-block job')
    parser.add_argument('--probe-p13', action='store_true', help='assert a known failing generic Giac case')
    args = parser.parse_args()
    if args.bench:
        measure(args.elf, args.long)
    elif args.probe_p13:
        large_root(args.elf)
    else:
        for suite in (recurrence, fallbacks, sums, radicals, pivots, bindings):
            suite(args.elf)
