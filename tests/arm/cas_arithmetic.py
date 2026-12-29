"""Exact keyboard arithmetic, fallback and cancelled default simplification.

The observable card, exact Ans and History are the contract. Count parser
entries to ensure the intended route was actually reached in the linked ELF.
"""
import argparse
import hashlib
from fractions import Fraction
from unicorn import UC_HOOK_CODE
from unicorn.arm_const import UC_ARM_REG_R0
from numeric import Calc, begin, take, RESULT
from fd import session, frames, snapshot, FatFs, H

PARSE = '_ZN4giac12giac_yyparseEPv'
SCRATCH = '_ZN4giac10parsed_genERKNS_3genEPKNS_7contextE'
TOKEN = '_ZN4giacL11__regrouperE'


def worker(path):
    c = Calc(path)
    seen = []
    token, = [v for k,v in c.sym.items() if k.split('.lto_priv.')[0]==TOKEN]
    def ordinary(u,*_):
        c.ordinary_context = u.reg_read(UC_ARM_REG_R0)
    pc=c.sym['_ZN14CalcArithmeticL8ordinaryEPN4giac7contextE']&~1
    c.u.hook_add(UC_HOOK_CODE,ordinary,begin=pc,end=pc)
    def hit(u, pc, size, tag):
        if tag == 'parse':
            seen.append(tag)
        else:
            raw = bytes(u.mem_read(u.reg_read(UC_ARM_REG_R0), 8))
            if raw[0]&31 == 13 and int.from_bytes(raw[4:], 'little') == token:
                assert raw[1] == 1, raw
                seen.append('regroup')
    for name, tag in [(PARSE, 'parse'), (SCRATCH, 'scratch')]:
        pc = c.sym[name]&~1
        c.u.hook_add(UC_HOOK_CODE, hit, tag, begin=pc, end=pc)
    c.u.ctl_flush_tb()
    return c, seen


def request(pair, expr, dec=False, deg=False):
    c, seen = pair
    seen.clear()
    begin(c, expr, dec, deg)
    c.worker()
    card = take(c)+(bytes(c.u.mem_read(RESULT+520, 4)),)
    return card, seen.count('parse'), seen.count('regroup')


def compare(path, baseline):
    trial = worker(path)
    old = worker(baseline) if baseline else None
    def check(expr, dec=False, deg=False, *, route=None, ref=None):
        r, count, regroup = request(trial, expr, dec, deg)
        if old:
            b, entries, token = request(old, expr, dec, deg)
            assert r == b and (token == regroup or (expr.startswith('[') and token > regroup == 1)), (expr, dec, deg, r, b, token, regroup)
            assert entries >= count, (expr, entries, count)
        if route is not None:
            assert count == route, (expr, count, route, r)
        if ref is not None:
            assert r[0] == 0 and r[1] == ref, (expr, ref, r)
        return r, count, regroup

    for expr, value in [
        ('0', '0'), ('-0', '0'), ('-2147483647', '-2147483647'),
        ('2+3*4', '14'), ('1+2^3','9'), ('-2^2','-4'), ('(-2)^2','4'), ('2^30','1073741824'), ('1/2/3/4', '1/24'), ('(1/2+1/3)*12', '10'),
        ('1/(2+3/(4+5))', '3/7'), ('(-(6/11))', '-6/11'),
        ('(-3)*(-5)-(-7)', '22'), ('2147483647/2147483647', '1'),
        ('('*16+'1'+')'*16, '1'), ('1+'*95+'1', '96')]:
        check(expr, route=0, ref=value)
        check('ans', route=1, ref=value)
    # Cross-check the parser, not merely a string of preselected results.
    for n in range(1, 26):
        a = 19*n+13
        b = 83*n+11
        t = 17*n+1
        expected = Fraction(a, b)-Fraction(t, a)
        check('(%d/%d)-(%d/%d)'%(a, b, t, a), deg=n%2, route=0, ref=str(expected))

    # Negative divisors can leave a negative denominator in this Giac.
    # Preserve its printed fraction and later numer()/denom() exactly.
    for expr in ['1/(-3)', '(1/2-1/3)/(7-9)', '1/(1-1)', '2147483647+1',
                 '46341*46341', '002', '1.25', '3/2.0', '2^3^2', '2^31', '2(3)',
                 '('*17+'1'+')'*17, '1+', 'ans', 'x:=2', 'x+7', 'purge(x)']:
        r, count, _ = check(expr)
        assert count > 0, (expr, r)
    check('1/2+1/3', True, route=1)
    check('1/2+1/3', route=0, ref='5/6')
    check('denom(ans)', route=1, ref='6')
    check('1/2+1/3', route=0, ref='5/6')
    check('numer(ans)', route=1, ref='5')
    # The small firmware leaves two desktop commands as symbolic calls.
    # Apply their actual context setters on both workers in that case.
    def set_mode(name,value):
        from calc import TEXT,word
        for c,_ in ([trial,old] if old else [trial]):
            if name=='integer_format':
                c.call(c.sym['_ZN4giac14integer_formatEiPKNS_7contextE'],value,c.ordinary_context)
            else:
                # GCC C++11 ABI short string, separate return-value storage.
                c.u.mem_write(TEXT,word(TEXT+8)+word(len(value))+value.encode()+b'\0'*8)
                c.call(c.sym['_ZN4giac12autosimplifyERKNSt7__cxx1112basic_stringIcSt11char_traitsIcESaIcEEEPKNS_7contextE'],TEXT+64,TEXT,c.ordinary_context)
    for setting in ('autosimplify(0)', 'autosimplify(2)'):
        check(setting)
        set_mode('autosimplify','Nop' if setting.endswith('0)') else 'simplify')
        assert check('1/2+1/3')[1] > 0
    check('autosimplify(1)')
    set_mode('autosimplify','regroup')
    check('1/2+1/3', route=0, ref='5/6')
    for setting, reset in [('epsilon(0.001)','epsilon(1e-12)'),
                           ('integer_format(16)','integer_format(10)'),
                           ('complex_mode(1)','complex_mode(0)')]:
        check(setting)
        if setting.startswith('integer_format'):set_mode('integer_format',16)
        assert check('1/2+1/3')[1] > 0
        check(reset)
        if reset.startswith('integer_format'):set_mode('integer_format',0)
        check('1/2+1/3', route=0, ref='5/6')
    for n in range(1, 14):
        check('Digits(%d)'%n)
        check('3/7', route=0, ref='3/7')
    check('Digits(12)')
    expr = '['+','.join(str(i) for i in range(1, 49))+']'
    _, count, tokens = check(expr, route=0, ref=expr)
    assert tokens == 1, (expr, count, tokens)
    assert check('[[1,2],[3,4]]', route=0, ref='[[1,2],[3,4]]')[2] == 1
    check('[[-1,0],[-0,-3]]', route=0, ref='[[-1,0],[0,-3]]')
    check('[-2147483647,0,2147483647]', route=0, ref='[-2147483647,0,2147483647]')
    for expr in ['[1,2,x]', '[[1],[2,3]]', '[1,2.5]', '[1,2+3]', '[1,[2,3]]', '[[[1,2]]]', '[true,false]']:
        assert check(expr, route=1)[2] > 1
    for expr in ['regroup', 'regroup(2+3)', 'regroup:=2', '1+2',
                 '[[1/2,1/3],[2/7,5/8]]', 'rref([[2,3],[2,4]])',
                 'solve(x^2=4,x)', 'diff(x^2,x)', 'int(x^2,x)', 'sum(ln(x),x,1,5)']:
        check(expr)
    print('PASS EXACT, signed-denominator and Giac fallback, Digits 1..13 and 48 integer leaves')


def keys(path, baseline):
    def ordinary(p):
        frames.clear()
        v = FatFs()
        req, changes, _ = session(p, '1 SLASH 2 PLUS 1 SLASH 3 ENTER . . F3 F3 SH ENTER ENTER . .', v)
        assert req == [(b'1/2+1/3',0),(b'ans',0)] and not changes
        assert v.files[H] == snapshot(1,b'E\t1/2+1/3\t5/6\t0.833333333333\nE\tans\t5/6\t0.833333333333\n')
        assert frames[9] == frames[11] != frames[10]
        return hashlib.sha256(b''.join(frames)).hexdigest()
    digest = ordinary(path)
    if baseline:
        assert ordinary(baseline) == digest
    print('PASS keypad F3 twice, Ans and saved history', digest)
    calc = Calc(path)
    literal, = [s for s in calc.sym if s.startswith('_ZN14CalcArithmeticL7literal')]
    array, = [s for s in calc.sym if s.startswith('_ZN14CalcArithmeticL12arrayLiteral')]
    scalar = b'(1/2+1/3)*12'
    matrix = b'[[1,2],[3,4]]'
    for point, expr in [(literal,scalar),(SCRATCH,scalar),(array,matrix),(SCRATCH,matrix)]:
        seed = b'E\t'+expr+b'\t0\n'
        v = FatFs({H:snapshot(1, seed)})
        events = '4 3 SLASH 4 7 ENTER . . UP UP F2 ENTER . ON . . . ON SH ENTER ENTER . .'
        req, changes, stopped = session(path, events, v, hold=3, skip=1, pause_at=(point,1))
        assert req == [(b'43/47',0),(expr,0),(b'ans',0)] and not changes
        assert len(stopped)==4 and stopped[0]==stopped[1]
        lines = b'E\t43/47\t43/47\t0.914893617021\nE\tans\t43/47\t0.914893617021\n'
        assert v.files['/calc_history.bak'] == snapshot(2, seed+lines)
    print('PASS ON at arithmetic, matrix and both scratch writes preserves 43/47 and history')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('elf')
    parser.add_argument('--baseline')
    args = parser.parse_args()
    compare(args.elf,args.baseline)
    keys(args.elf,args.baseline)
