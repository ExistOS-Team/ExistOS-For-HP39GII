"""Math catalog/linked Giac inventory and ARM regression. No physical timings."""
import argparse
import csv
from pathlib import Path
import struct

from elftools.elf.elffile import ELFFile
from numeric import Calc, answer
from calc import TEXT
from editor import replay
from fatfs import snapshot
from keypad import KEYS

CASES = {
    'harmonic(4)': '25/12', 'bitand(6,3)': '2', 'bitor(6,3)': '7',
    'bitxor(6,3)': '5', 'hamdist(7,3)': '1', 'smod(13,5)': '-2',
    'iquorem(17,5)': '[3,2]', 'list2mat([1,2,3,4],2)': 'matrix[[1,2],[3,4]]',
    'mat2list([[1,2],[3,4]])': '[1,2,3,4]',
    'stddevp([1,2,3])': '1', 'reverse([1,2,3])': '[3,2,1]',
    'cumSum([1,2,3])': '[1,3,6]', 'append([1,2],3)': '[1,2,3]',
    'concat([1,2],[3])': '[1,2,3]', 'mid([1,2,3,4],1,2)': '[2,3]',
    'remove(2,[1,2,2,3])': '[1,3]', 'flatten([[1,2],[3]])': '[1,2,3]',
    'poisson_icdf(1,0.5)': '1', 'snedecor(2,2,1)': '1/4',
    'uniform_cdf(0,10,5)': '1/2',
    'rowdim([[1,2,3],[4,5,6]])': '2', 'coldim([[1,2,3],[4,5,6]])': '3',
    'dim([[1,2],[3,4]])': '[2,2]', 'l1norm([1,-2])': '3',
    'linfnorm([1,-2])': '2', 'trunc(3.8)': '3', 'trunc(-3.8)': '-3',
    'uniform(0,10,5)': '1/10', 'uniform_icdf(0,10,0.5)': '5',
    'geometric_icdf(0.5,0.5)': '1', 'exponential_icdf(2,0)': '0',
    'convert(1_m,_cm)': '100._(cm)', 'mksa(1_cm)': '.1e-1_m',
    'ufactor(1_m,_cm)': '100._(cm)', 'usimplify(1_N*1_m)': '1_J',
}
UNCHANGED = {'bitnot(3)': 'bitnot(3)', 'beta_cdf(2,2,0.5)': 'beta_cdf(2,2,.5)',
             'gamma_cdf(2,1,1)': 'gamma_cdf(2,1,1)', 'rows([[1,2]])': 'rows([[1,2]])'}
ALIASES = {'derive(x^2,x)': '2*x', 'normald_cdf(0,1,0)': '1/2',
           'arclen(x,x,0,1)': 'sqrt(2)', 'cumsum([1,2,3])': '[1,3,6]',
           'isPrime(13)': 'true'}
ALIAS_NAMES = dict(zip((x.split('(',1)[0] for x in ALIASES),
                       ('diff','normal_cdf','arcLen','cumSum','isprime')))
CONTROLS = {'diff(x^2,x)': '2*x', 'normal_cdf(0,1,0)': '1/2',
            'arcLen(x,x,0,1)': 'sqrt(2)', 'isprime(13)': 'true',
            'fMin(x^2,x)': 'seq[0]', 'fMax(-x^2,x)': 'seq[0]',
            'ztrans(2^n,n,z)': 'z/(z-2)', 'invztrans(z/(z-2),z,n)': '2^n',
            'implicit_diff(x^2+y^2=1,x,y)': '-2*x/(2*y)',
            'pade(exp(x),x,4,2)': '(-6*x-24)/(x^3-6*x^2+18*x-24)',
            'cholesky([[4,2],[2,3]])': '[[2,0],[1,sqrt(2)]]',
            'rank([[1,2],[2,4]])': '1', 'stddev([1,2,3])': '1/3*sqrt(6)'}
CATEGORIES = {'plot': 'graph-object/not-Calc-renderer',
              'plot3d': 'graph-object/not-Calc-renderer',
              'ans': 'Calc-special-expression',
              'if': 'parser-syntax', 'while': 'parser-syntax',
              'for': 'parser-syntax', 'iferr': 'parser-syntax',
              'read': 'file/desktop-operation', 'write': 'file/desktop-operation',
              'readwav': 'file/desktop-operation', 'plotfunc': 'graph-object/not-Calc-renderer',
              'union': 'operator/not-call-template'}
CATEGORIES.update({'besselI':'not-implemented','besselJ':'not-implemented'})
CATEGORIES.update({x.split('(',1)[0]: 'symbolic-probe-no-evaluation' for x in UNCHANGED})
CASES.update({'lname(x+y+2)': '[x,y]', 'coth(1)': '1/tanh(1)',
              'csch(1)': '1/sinh(1)', 'sech(1)': '1/cosh(1)',
              'acot(1)': '1/4*pi', 'asec(2)': '1/3*pi', 'acsc(2)': '1/6*pi',
              'distance([0,0],[3,4])': '5'})


CASES.update({
    'op(x+2)': 'x,2',
    'has(x+y,x)': '1',
    'factors(x^2-1)': '[x-1,1,x+1,1]',
    'cyclotomic(3)': '[1,1,1]',
    'evalc((1+i)^2)': '2*i',
    'float2rational(0.25)': '1/4',
    'eliminate([x+y-2,x-y],[y])': '[2*x-2]',
    'matrix(2,2,1)': 'matrix[[1,1],[1,1]]',
    'augment([[1],[2]],[[3],[4]])': '[[1,3],[2,4]]',
    'col([[1,2],[3,4]],0)': '[1,3]',
    'row([[1,2],[3,4]],0)': '[1,2]',
    'colnorm([[1,2],[3,4]])': '6',
    'rownorm([[1,2],[3,4]])': '7',
    'rowSwap([[1,2],[3,4]],0,1)': '[[3,4],[1,2]]',
    'colSwap([[1,2],[3,4]],0,1)': '[[2,1],[4,3]]',
    'distance2([0,0],[3,4])': '25',
    'acoth(2)': '1/2*ln(3)',
    'acos2asin(acos(x))': '-asin(x)+1/2*pi',
    'asin2acos(asin(x))': '-acos(x)+1/2*pi',
    'atan2asin(atan(x))': 'asin(x/sqrt(x^2+1))',
    'atan2acos(atan(x))': '-acos(x/sqrt(x^2+1))+1/2*pi',
    'expexpand(exp(x+y))': 'exp(x)*exp(y)',
    'even(12)': '1',
    'odd(13)': '1',
    'divisors(12)': 'set[1,2,3,4,6,12]',
    'ifactors(30)': '[2,1,3,1,5,1]',
    'jacobi_symbol(2,7)': '1',
    'legendre_symbol(2,7)': '1',
    'asc("AB")': '[65,66]',
    'char([65,66])': '"AB"',
    'count_eq(2,[1,2,2])': '2',
    'count_inf(2,[1,2,3])': '1',
    'count_sup(2,[1,2,3])': '1',
    'deltalist([1,3,6])': '[2,3]',
    'head([3,2])': '3',
    'tail([3,2])': '[2]',
    'frequencies([1,1,2,3])': '[[1,.5],[2,.25],[3,.25]]',
    'quantile([1,2,3,4,5],0.5)': '3',
    'power_regression([1,2,3],[1,4,9])': '2,1',
    'betad(1,2,0.5)': '1',
    'betad_cdf(1,2,0.5)': '0.75',
    'betad_icdf(1,2,0.75)': '0.5',
    'gammad(1,2,0)': '2',
    'gammad_cdf(1,1,1.0)': '0.632120558829',
    'gammad_icdf(1,1,0.5)': '0.69314718056',
    'cauchy(0,1,0)': '1/pi',
    'cauchy_cdf(0,1,0)': '1/2',
    'cauchy_icdf(0,1,0.5)': '0.0',
    'weibull(1,2,1)': '1/2*exp(-1/2)',
    'weibull_cdf(1,2,1)': '-exp(-1/2)+1',
    'weibull_icdf(1,2,0.5)': '1.38629436112',
})


# R2 additions: use non-unit inputs where parameter order matters.
CASES.update({
    'polyEval([1,2,3],2)': '11',
    'poly2symb([1,2,3],x)': 'x*(x+2)+3',
    'symb2poly(x^2+2*x+3,x)': 'poly1[1,2,3]',
    'submatrix([[1,2,3],[4,5,6],[7,8,9]],0,1,1,2)': '[[2,3],[5,6]]',
    'blockmatrix(2,2,[[[1]],[[2]],[[3]],[[4]]])': '[[1,2],[3,4]]',
    'fmod(-5.5,2)': '0.5', 'polygamma(1,2)': '1/6*pi^2-1',
    'map([1,2,3],x->x^2)': '[1,4,9]',
    'negbinomial(1,0.25,2)': '0.140625',
    'negbinomial_cdf(1,0.25,2)': '0.578125',
    'negbinomial_icdf(1,0.25,0.57)': '2',
})
# System 4.0: unique additions to the shipped registry. Independent
# keyboard/renderer and random-list property checks are in verification/.
CASES.update({'nInt(x^2,x,0,1)':'0.333333333333','piecewise(2<3,4,5)':'4',
              'piecewise(2>3,4,5)':'5','complex(2,-3)':'2-3*i',
              'sortd([1,3,2,2])':'[3,2,2,1]','choice([7])':'7',
              'shuffle([4,4,4])':'[4,4,4]'})

# Day-to-day additions discovered against the sealed 4.0 linked evaluator.
CASES.update({'left([1,2,3,4],2)':'[1,2]',
              'right([1,2,3,4],2)':'[3,4]',
              'find([3,2,3,4],3)':'[0,2]',
              'select(x->x>2,[1,3,2,4])':'[3,4]',
              'zip([1,2],[3,4])':'matrix[[1,3],[2,4]]',
              'mRowAdd(2,[[1,2],[3,4]],0,1)':'[[1,2],[5,8]]',
              'rectangular_coordinates([2,pi/2])':'[0,2]',
              'realroot(x^3-x-1)':'[[[0,2],1]]'})
# 4.0 template-round additions tested in the previous linked evaluator.
CASES.update({'linspace(0,1,5)':'[0,1/4,1/2,3/4,1]', 'range(2,6)':'[2,3,4,5]',
              'prepend([2,3],1)':'[1,2,3]', 'rotate([1,2,3],1)':'[2,3,1]',
              'shift([1,2,3],1)':'[2,3,0]',
              'mRow(2,[[1,2],[3,4]],0)':'[[2,4],[3,4]]',
              'rowspace([[1,2],[2,4]])':'[[1,2]]',
              'pivot([[2,4],[1,3]],0,0)':'[[2,4],[0,2]]',
              'classes([1,2,2,3],0,1)':'[[1 .. 2,1],[2 .. 3,2],[3 .. 4,1]]',
              'randNorm(2,0)':'2','randbinomial(4,1)':'4','evalb(2+2=4)':'true',
              'romberg(x^2,x,0,1)':'0.333333333333'})
R2_REGRESSION = {
    'exponential_regression([0,1,2],[3,6,12])': (2.0,3.0),
    'logarithmic_regression([1,2,4],[3,5,7])': (2.8853900817779268,3.0),
}


def negative_binomial_endpoints(c):
    for args, result in [
        ('1,1/4,57/100','2'), ('2.,1/2,1/2','1'),
        ('1,1/2,1-1/2^20','19'), ('1,1/2,1-1/2^80','79'), ('2,.3,.999','25'),
        ('8,1/2,1','oo'), ('8,1,1','0'), ('8,1/2,0','0'),
    ]:
        assert answer(c,'negbinomial_icdf('+args+')')==result
    for args in ('0,1/2,1/2','2.1,1/2,1/2','2,0,1/2','2,-1/2,1/2',
                 '2,3/2,1/2','2,1+i,1/2','2,1/2,-1/2','2,1/2,3/2'):
        assert 'Bad Argument Value' in answer(c,'negbinomial_icdf('+args+')',status=4)
    for args in ('2000,1/3,1/2','10,0.3,1-1/2^53'):
        assert answer(c,'negbinomial_icdf('+args+')',status=4)=='undef'
    for expr,result in [
        ('negbinomial(2,1,0)','1'), ('negbinomial(2,1,2)','0'),
        ('negbinomial(2.,1.,-1)','0'), ('negbinomial_cdf(2,1,0)','1'),
        ('negbinomial_cdf(2,1,-1)','0'), ('negbinomial_cdf(2,1,4)','1'),
        ('negbinomial_cdf(2,1,-1,0)','1'), ('negbinomial_cdf(2,1,0,2)','0'),
        ('negbinomial_cdf(2,1,-3,-1)','0'),
    ]:
        assert answer(c,expr)==result
    print('PASS 9 negative-binomial degenerate PMF/CDF cases')
    print('PASS 18 negative-binomial quantile endpoint, tail, fraction and rejection cases')


def inventory(path, c):
    def length(symbol):
        with open(path, 'rb') as f:
            return ELFFile(f).get_section_by_name('.symtab').get_symbol_by_name(symbol)[0]['st_size']

    def cstr(ptr):
        return bytes(c.u.mem_read(ptr, 128)).split(b'\0', 1)[0].decode()

    tab = '_ZN4giac23builtin_lexer_functionsE'
    count = c.read32(c.sym['_ZN4giac30builtin_lexer_functions_numberE'])
    if tab in c.sym:
        stride = length(tab) // count
        assert stride == 12
    else:
        tab = '_ZN4giac14hpBuiltinNamesE'
        stride = length(tab) // count
        assert stride == 4
        assert length('_ZN4giac13hpBuiltinMetaE') == count
    names = [cstr(c.read32(c.sym[tab] + stride*i)) for i in range(count)]
    ptrs = '_ZN4giac24builtin_lexer_functions_E'
    assert length(ptrs) == count*4
    # This ARM firmware uses NO_UNARY_FUNCTION_COMPOSE (khicas/config.h).
    # Registration -> at_* slot -> alias_at_* slot -> 32-byte unary
    # descriptor. Compare the real eval pointer + quote bit, not just
    # the registration address. Require matching ELF symbol kinds/sizes.
    with open(path,'rb') as f:
        symbols = list(ELFFile(f).get_section_by_name('.symtab').iter_symbols())
    obj4 = {s['st_value'] for s in symbols if s['st_size']==4 and 'alias_at_' in s.name}
    obj32 = {s['st_value'] for s in symbols if s['st_size']==32 and s['st_info']['type']=='STT_OBJECT'}
    fn_names = {s['st_value']:s.name for s in symbols if s['st_info']['type']=='STT_FUNC'}
    functions = []
    for i in range(count):
        at = c.read32(c.sym[ptrs]+4*i)
        alias_at = c.read32(at) if at else 0
        descriptor = (c.read32(alias_at) & ~3) if alias_at in obj4 else 0
        op = c.read32(descriptor+24) if descriptor in obj32 else 0
        quote = (c.read32(descriptor+28) & 1) if op else 0
        functions.append((fn_names[op],quote) if op in fn_names else None)
    assert sum(x is not None for x in functions)>count*9//10

    from catalog_abi import has_r11,rows as catalog_rows
    if has_r11(c):
        rows=[(n,t,cat,back,freq,flags) for n,t,h,cat,back,freq,flags in catalog_rows(c)]
    else:
        cat = '_ZL8kCatalog'
        rows = []
        for i in range(length(cat)//16):
            name, template, hint, section, back, freq, flags = struct.unpack(
                '<III4B', c.u.mem_read(c.sym[cat]+16*i, 16))
            rows.append((cstr(name), cstr(template), section, back, freq, flags))
    keywords = '_ZN4giac20lexer_tab_int_valuesE'
    int_names = {cstr(c.read32(c.sym[keywords] + i)) for i in range(0,length(keywords),16)}
    return names, functions, rows, int_names

def filter_tests(c, rows):
    # Independent stable-order oracle for all categories, old/new ranks,
    # upper/lower searches, substring ties, misses, and capacity boundaries.
    fn = next(a for k,a in c.sym.items() if k.startswith('_Z17calcCatalogFilter'))
    get = next(a for k,a in c.sym.items() if 'CalcCatalogMatchesixEi' in k)
    assert {'betad_cdf', 'betad_icdf'} <= {r[0] for r in rows[256:]}
    for expr,value in [
        ('weibull(1,1,0)','1'), ('weibull(1,2,3,3)','1/2'),
        ('weibull(1/2,2,0)','oo'), ('weibull(2,2,0)','0'),
        ('weibull(2,1,-1)','0'), ('weibull(1/2,1,3,2)','0'),
        ('weibull_cdf(1,2,-1)','0'), ('weibull_cdf(1/2,2,3,3)','0'),
        ('weibull_cdf(1,2,3,2,5)','-1/exp(1)+1'),
        ('weibull_cdf(2,1,oo)','1'), ('weibull(1,2,oo)','0'),
        ('weibull_icdf(1,2,3,0)','3'), ('weibull_icdf(2,1,1)','oo'),
        ('weibull(1,2,x)','1/2*exp(-1/2*x)'),
    ]:
        assert answer(c,expr)==value,(expr,answer(c,expr),value)
    for expr in ['weibull(0,1,0)', 'weibull(-1,1,1)','weibull_cdf(1,0,0)',
                 'weibull_icdf(1,1,-1/2)', 'weibull_icdf(1,1,3/2)']:
        assert 'Bad Argument Value' in answer(c,expr,status=4)
    print('PASS 19 Weibull support, density limit, quantile, location, domain and symbolic checks')
    for b in ('besselI','besselJ'):
        assert 'not implemented' in answer(c,b+'(0,0)',status=4)
    keys = ['', 's', 'S', 'int', 'UNIFORM', 'cumS', 'XxX']
    keys += [x[0] for x in rows]
    keys += sorted({x[0][-3:] for x in rows})
    home = ['fsolve', 'linsolve', 'inv', 'gcd', 'mean']
    def letters(name):
        return ''.join(ch for ch in name.lower() if ch.isalpha())
    keys += sorted({letters(r[0]) for r in rows if not r[0].isalpha()})
    pinyin = {}
    if any('kPinyinEntries' in n for n in c.sym):
        data = Path(__file__).resolve().parents[2]/'tools/catalog-pinyin'
        for datafile in ('labels.tsv', 'aliases.tsv'):
            for line in (data/datafile).read_text().splitlines():
                if not line or line.startswith('#'): continue
                name, term, syllables = line.split('\t')
                key = ''.join(syllable[0] for syllable in syllables.split())
                pinyin.setdefault(name, set()).add(key)
        assert set(pinyin)=={r[0] for r in rows}
        for q in sorted({key[:i] for ks in pinyin.values() for key in ks
                         for i in range(2,len(key)+1)}):
            keys.append(q)
        for q in sorted({key[i:j] for ks in pinyin.values() for key in ks
                         for i in range(1,len(key)-1) for j in range(i+2,len(key)+1)}):
            keys.append(q)
        keys += ['CEILING','Transpose','eigenvalues','transpos','JF', 'QH', 'Jf', 'LC', 'FC', '000', '_', '_cd',
                 'aaaaaaaaaaaaaaaaaaaaaaa']
        keys = list(dict.fromkeys(keys))
    checks = 0
    for cat in range(8):
        for query in keys:
            q = query.lower()
            def group(original):
                name = original.lower()
                if name.startswith(q): return 0
                if q in name: return 2
                if len(q) >= 3 and q.isalpha() and letters(name).startswith(q): return 0
                if len(q) >= 2 and q.isalpha():
                    initials = pinyin.get(original, ())
                    if q in initials: return 1
                    if any(k.startswith(q) for k in initials): return 3
                    if original=={'ceiling':'ceil','transpose':'tran','eigenvalues':'eigenvals'}.get(q): return 4
                    if any(q in k[1:] for k in initials): return 5
                return -1
            ids = [i for i,r in enumerate(rows) if (not cat or r[2]==cat)
                   and group(r[0]) >= 0]
            if q:
                ids.sort(key=lambda i: (group(rows[i][0]), rows[i][4]))
            elif not cat:
                def priority(i):
                    name, _, _, _, rank, flags = rows[i]
                    if name in home: return (0, home.index(name))
                    return (2 if flags & 1 else 1, rank)
                ids.sort(key=priority)
                assert [rows[i][0] for i in ids[:5]] == home
            c.u.mem_write(TEXT, query.encode()+b'\0')
            cap = [1,7,len(rows)] if query in ('','s','int') else [len(rows)]
            for n in cap:
                got = c.call(fn, cat, TEXT, TEXT+1024, n)
                assert got == len(ids[:n]), (cat,query,n,got,ids)
                assert [c.call(get, TEXT+1024, j) for j in range(got)] == ids[:n], (cat,query,n)
                checks += 1
    print('PASS', checks, 'filter order/capacity checks')

def user_entry(path):
    # Input uses the physical ALPHA legends, not injected strings.
    KEYS.update({'VARS':24,'XTPHIN':19,'LN':35,'LOG':36,'COMMA':48,'LB':42,'TAN':34})
    for keys, expected in [
        ('MATH LN VARS 9 F5 4 ENTER . .', b'E\tharmonic(4)\t25/12\t2.08333333333\n'),
        ('MATH MATH LOG 4 VARS SLASH XTPHIN F5 6 RIGHT 3 ENTER . .', b'E\tbitand(6,3)\t2\n'),
        ('MATH 4 VARS 2 F5 X X2 ENTER . .', b'E\ttaylor(x^2,x=0,5)\tx^2\n'),
        ('MATH LB LOG TIMES 4 F5 1 COMMA 2 COMMA 3 COMMA 4 RIGHT RIGHT 2 ENTER . .',
         b'E\tlist2mat([1,2,3,4],2)\tmatrix[[1,2],[3,4]]\n'),
        # These two entries are physically beyond the old byte index limit.
        ('MATH MATH SIN 4 VARS XTPHIN DOWN F5 1 RIGHT 2 RIGHT 0 DOT 5 ENTER . .',
         b'E\tbetad_cdf(1,2,0.5)\t0.75\n'),
        ('MATH MATH SIN 4 VARS XTPHIN DOWN DOWN F5 1 RIGHT 2 RIGHT 0 DOT 7 5 ENTER . .',
         b'E\tbetad_icdf(1,2,0.75)\t0.5\n'),
        ('MATH COS RP COMMA XTPHIN F5 NEG 5 DOT 5 RIGHT 2 ENTER . .',
         b'E\tfmod(-5.5,2)\t0.5\n'),
        ('MATH SLASH SIN TAN F5 1 RIGHT 0 DOT 2 5 RIGHT 2 ENTER . .',
         b'E\tnegbinomial(1,0.25,2)\t0.140625\n'),
    ]:
        _, data = replay(path, keys, True)
        assert data == snapshot(1,expected), (keys,data)
    print('PASS eight MATH typing, insertion, cursor, ENTER and persisted history routes')

def main(path, output=None):
    c = Calc(path)
    names, funcs, rows, int_names = inventory(path,c)
    listed = {r[0] for r in rows if not (r[5]&128)}
    formula_names = {r[0] for r in rows if r[5]&128}
    templates = {n:(t,b) for n,t,_,b,_,_ in rows}
    assert templates['taylor']==('taylor(,x=0,5)',7)
    assert templates['solve']==('solve(,x)',3)
    assert templates['csolve']==('csolve(,x)',3)
    assert templates['fsolve']==('fsolve(,x,)',4)
    assert answer(c,'csolve(x^2+1,x)')==answer(c,'csolve(x^2=-1,x)')=='list[i,-i]'
    assert answer(c,'fsolve(x-2,x,0)')==answer(c,'fsolve(x=2,x,0)')=='2'
    assert templates['list2mat']==('list2mat([],)',3)
    from catalog_expansion_review import EXPECTED_COMMANDS, EXPECTED_ROWS, FORMULAS, R6_MANIFEST
    assert len(listed)==EXPECTED_COMMANDS and len(formula_names)==len(FORMULAS) and len(rows)==EXPECTED_ROWS
    assert len({r[0].lower() for r in rows})==len(rows)
    from catalog_expansion_review import CASES as new_cases, EXTRA_CASES, FINAL_ALG_CASES, STAT_EXAMPLES, check_stats
    CASES.update(new_cases|EXTRA_CASES|FINAL_ALG_CASES)
    check_stats(c)
    verified = {a.split('(',1)[0] for a in CASES | CONTROLS}
    verified.update(e.split('(',1)[0] for e in R2_REGRESSION)
    for e, expected in R2_REGRESSION.items():
        actual = tuple(map(float,answer(c, 'approx('+e+')').split(',')))
        assert len(actual)==len(expected) and all(abs(a-b)<1e-8 for a,b in zip(actual,expected)), (e,actual)
    verified.update(STAT_EXAMPLES)
    for row in R6_MANIFEST:
        assert answer(c,row[9])==row[10],(row[0],row[9])
        verified.add(row[0])
    assert verified <= listed
    for ex, expected in (CASES | UNCHANGED | ALIASES | CONTROLS).items():
        actual=answer(c,ex)
        if (ex,actual) in {('sin2costan(sin(x))','tan(x)*cos(x)'),
                             ('expln2trig(exp(i*x))','i*sin(x)+cos(x)')}:
            assert answer(c,'normal(('+actual+')-('+expected+'))')=='0'
        else:
            assert actual==expected,(ex,expected,actual)
    assert answer(c, 'harmonic(1000001)', status=4)=='Harmonic resource limit'
    assert answer(c, 'plot(x,x)')=='Graphic object'
    assert 'syntax error' in answer(c,'union([1,2],[2,3])',status=1)
    print('PASS', len(CASES | CONTROLS)+len(R2_REGRESSION), 'catalog values;', len(ALIASES), 'aliases;',
          len(UNCHANGED), 'symbolic non-results plus syntax, graph, harmonic-bound controls')
    old_examples = Path(__file__).with_name('math_release_legacy.txt').read_text().splitlines()
    legacy_names = {e.split('(',1)[0] for e in old_examples}
    assert legacy_names | verified == listed
    for e in old_examples:
        got=answer(c,e)
        assert got and got not in (e,'undef','Graphic object'), (e,got)
    assert answer(c,'normal(taylor(x^2,x=0,5)-x^2)')=='0'
    assert answer(c,'approx(snedecor_cdf(2,2,1))')=='0.5'
    print('PASS', len(old_examples), 'legacy Calc statuses/result smoke checks')
    if output:
        # Shared evaluator/quote bits suggest an alias, but grammar,
        # formatting or argument semantics may still differ.
        same = {}
        for n,f in zip(names,funcs):
            if n in listed and f:
                same.setdefault(f,[]).append(n)
        byname = {n:f for n,f in zip(names,funcs)}
        with output.open('w', newline='') as fp:
            w=csv.writer(fp,lineterminator='\n',delimiter='\t')
            w.writerow(['spelling','classification','listed_alias','linked_evaluator'])
            for n in sorted(set(names) | listed | formula_names | int_names | CATEGORIES.keys() | ALIAS_NAMES.keys()):
                aliases = same.get(byname.get(n), [])
                if n in formula_names:
                    tag = 'formula-template/not-CAS-command'
                elif n in listed:
                    tag = 'catalog+value' if n in verified else 'catalog+legacy-smoke'
                elif n in ALIAS_NAMES:
                    tag, aliases = 'checked-equivalent', [ALIAS_NAMES[n]]
                elif n in CATEGORIES:
                    tag = CATEGORIES[n]
                elif n in int_names:
                    tag = 'parser-keyword/operator/constant'
                elif aliases:
                    tag = 'shared-evaluator-candidate'
                elif n.startswith(('_', '%')):
                    tag = 'reserved-spelling'
                else:
                    tag = 'registered-unclassified'
                w.writerow([n,tag,';'.join(aliases),(byname.get(n) or ('-',0))[0]])
    print('Catalog', len(rows), 'lexer', len(names), 'exact overlap',len(set(names)&listed))
    filter_tests(c, rows)
    user_entry(path)
    negative_binomial_endpoints(c)

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('elf',type=Path)
    p.add_argument('--inventory',type=Path)
    args=p.parse_args()
    main(args.elf,args.inventory)
